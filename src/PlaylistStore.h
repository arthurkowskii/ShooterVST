#pragma once

#include "Dsp.h"
#include "Engine.h"
#include "Selection.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>

#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace shooter
{

/** Neutral, non-destructive per-entry settings. Neutral values reproduce v1. */
struct EditSettings
{
    double start = 0.0;
    double end = 1.0;
    float tuneSemitones = 0.0f;
    float pan = 0.0f;
    float levelDb = 0.0f;
    bool reverse = false;
    bool invert = false;
    bool swapChannels = false;
};

struct PlaylistEntry
{
    juce::File file;
    juce::String displayName;
    std::shared_ptr<const Sample> sample;
    PlaybackItem item;
    EditSettings edit;
    bool legacyMono = false;
    bool missing = false;
    juce::String error;
};

/** One insert in a lane rack. `id` is stable while the slot exists: the audio
    thread keeps DSP state indexed by it, so reordering never moves filter memory
    into a different effect. */
struct FxSlot
{
    int id = 0;
    EffectType type = EffectType::none;
    bool bypassed = false;
    int modelVersion = 0; // 0 = legacy, 1 = measured Disperser
    std::array<float, maxEffectParams> params {};

    float param (int index) const noexcept
    {
        return juce::isPositiveAndBelow (index, maxEffectParams)
                   ? params[(size_t) index] : 0.0f;
    }
};

/** Why a playlist create/rename was refused. The UI shows the matching message
    instead of guessing from a bool. */
enum class PlaylistEditError
{
    none,
    invalidPlaylist,
    notCustom,
    emptyName,
    nameTooLong,
    duplicateName,
    limitReached,
    failed
};

struct PlaylistEditResult
{
    bool ok = false;
    PlaylistEditError error = PlaylistEditError::none;
    int index = -1;
    juce::String name;

    explicit operator bool() const noexcept { return ok; }

    /** Stable machine code for the WebView bridge (empty on success). */
    static juce::String errorCode (PlaylistEditError error);

    /** Human-readable, user-facing message (empty on success). */
    static juce::String describe (PlaylistEditError error);
};

/** Message-thread model of the playlists, lane mixer and insert racks.

    Four default playlists always exist and cannot be removed; any playlist can
    be renamed without changing its immutable lane id. Up to 12 custom playlists
    can be added (16 total). Every decoded Sample is owned for the lifetime of
    the processor so the audio thread can keep raw Sample pointers; per-entry
    edits live in PlaybackItem values that are copied into voices at trigger
    time.
*/
class PlaylistStore
{
public:
    explicit PlaylistStore (Engine& engine);

    int getNumPlaylists() const noexcept;
    juce::String getPlaylistName (int playlist) const;
    bool isCustomPlaylist (int playlist) const;
    int getLaneId (int playlist) const;

    PlaylistMode getPlaylistMode (int playlist) const;

    /** Sets Sequence or Random. Returns false only for an invalid playlist;
        setting the current mode again is a successful no-op. */
    bool setPlaylistMode (int playlist, PlaylistMode mode);

    /** Validating create. Names are trimmed, case-insensitively unique and at
        most maxPlaylistNameLength characters; duplicates and overflow are
        reported, never silently suffixed. */
    PlaylistEditResult addCustomPlaylistChecked (const juce::String& name);

    /** Validating rename for any playlist, base or custom. The lane id, its
        samples, edits, mixer, offset and FX chain are untouched. */
    PlaylistEditResult renamePlaylistChecked (int playlist, const juce::String& name);

    int addCustomPlaylist (const juce::String& name);
    bool renamePlaylist (int playlist, const juce::String& name);
    bool removePlaylist (int playlist);

    int getNumFiles (int playlist) const;
    const PlaylistEntry* getEntry (int playlist, int index) const;
    int getMissingCount (int playlist) const;

    int addFiles (int playlist, const juce::StringArray& paths);
    void removeFile (int playlist, int index);
    void clear (int playlist);

    /** Applies one parameter to every selected entry in a single store update.

        Only the named field changes; all other settings (and other entries that
        share the same decoded file) are untouched. Publishing happens once per
        affected playlist, so the audio thread sees either the old or the new
        PlaybackItem for an entry, never a partial edit.
    */
    bool applyEdit (const std::vector<EntryRef>& refs, EditField field, double value);

    /** Finds the next detected transient after the entry's current Start and
        strictly before its End.

        `sensitivity` is the editor-local tool setting, normalized to 0..1.
        0.5 reproduces the historical 0.3.3 detector exactly; higher values
        lower the detector gates and select weaker attacks. Non-finite and
        out-of-range values are sanitized. The search never wraps and never
        reads or writes End or any other setting.

        Returns false and leaves `nextStart` untouched when the entry has no
        decoded sample, when no onset exists in that range, or when the onset
        would not advance Start. Message thread only: onsets are cached per
        (decoded Sample, sensitivity level), so repeated taps are a binary
        search, not a rescan. Changing sensitivity never edits Start or touches
        published playback state by itself.
    */
    bool findNextTransientStart (EntryRef ref, double sensitivity, double& nextStart);

    /** Number of full PCM analyses performed by findNextTransientStart(). Used
        by the tests to prove the cache prevents repeated scanning. */
    int getTransientAnalysisCount() const noexcept { return transientAnalysisCount; }

    /** Number of cached onset lists. Capped by maxTransientCacheEntries. */
    int getTransientCacheSize() const noexcept { return (int) transientOnsets.size(); }

    /** Upper bound on the number of cached onset lists. */
    int getTransientCacheCapacity() const noexcept { return maxTransientCacheEntries; }

    // Lane mixer. Neutral values are 0 dB and centre (unity, no extra gain).
    float getPlaylistVolumeDb (int playlist) const;
    float getPlaylistPan (int playlist) const;
    bool setPlaylistVolume (int playlist, float db);
    bool setPlaylistPan (int playlist, float pan);

    /** Per-lane launch delay in milliseconds, 0..3000. Default 0 for legacy
        states. Finite values are clamped; non-finite input is rejected. */
    double getPlaylistOffsetMs (int playlist) const;
    bool setPlaylistOffsetMs (int playlist, double milliseconds);

    // Insert rack (ordered, independent per lane).
    int getNumFxSlots (int playlist) const;
    const FxSlot* getFxSlot (int playlist, int orderIndex) const;
    const FxSlot* getFxSlotById (int playlist, int slotId) const;
    int getFxSlotOrder (int playlist, int slotId) const;
    bool addFxSlot (int playlist, EffectType type);
    bool removeFxSlot (int playlist, int slotId);
    bool moveFxSlot (int playlist, int slotId, int direction);
    bool setFxBypass (int playlist, int slotId, bool bypassed);
    bool setFxParam (int playlist, int slotId, int paramIndex, float value);

    void publishAll();

    juce::ValueTree createState() const;

    /** Restores playlists. Returns false only when a tree with a wrong root is
        supplied; the previous content is then left untouched. An absent tree
        means "reset to defaults" and returns true. */
    bool restoreState (const juce::ValueTree& playlists);

    static bool isSupportedFile (const juce::File& file);

    std::function<void()> onChanged;

    static constexpr int maxSampleSeconds = 120;
    static constexpr int maxPlaylistNameLength = 24;

private:
    struct Playlist
    {
        juce::String name;
        bool custom = false;
        int laneId = 0;
        PlaylistMode mode = PlaylistMode::sequence;
        float volumeDb = 0.0f;
        float pan = 0.0f;
        double offsetMs = 0.0;
        std::vector<FxSlot> fxSlots;
        std::vector<PlaylistEntry> entries;
    };

    bool isValidPlaylist (int playlist) const noexcept;
    void publish (int playlist);
    void publishChain (int playlist);
    void publishOrder();
    void notify();
    void refreshItem (PlaylistEntry& entry);
    PlaybackItem makeItem (const PlaylistEntry& entry) const;
    void loadEntry (Playlist& playlist, const juce::String& path,
                    const EditSettings& edit, bool legacyMono);
    std::shared_ptr<const Sample> decodeSample (const juce::File& file, juce::String& error);
    int allocateLaneId() const;
    int allocateSlotId (const Playlist& playlist) const;
    void resetEngineLanes();

    Engine& engine;
    juce::AudioFormatManager formats;

    std::vector<Playlist> playlists;

    // Last chain type published per lane/slot id, used to request a DSP reset
    // when a slot is retyped or removed.
    std::array<std::array<EffectType, maxFxSlots>, maxPlaylists> publishedFxTypes {};

    // Every decoded sample stays alive until the processor dies. This keeps
    // voice pointers valid without reference counting on the audio thread.
    // Entries that reference the same path share one decoded Sample.
    std::map<juce::String, std::shared_ptr<const Sample>> sampleCache;

    struct TransientCacheKey
    {
        const Sample* sample = nullptr;
        int level = 0;

        bool operator< (const TransientCacheKey& other) const noexcept
        {
            return sample != other.sample
                       ? std::less<const Sample*>() (sample, other.sample)
                       : level < other.level;
        }
    };

    struct TransientCacheEntry
    {
        std::vector<int> onsetFrames;
        juce::uint64 lastUse = 0;
    };

    void evictOldestTransientCacheEntry();

    // Onset lists keyed by the decoded Sample and the quantized sensitivity
    // level. Samples are immutable and outlive the store, so a raw key is
    // stable. The level dimension makes a cached response valid for exactly one
    // detector setting. Only the message thread touches this; the audio
    // callback never analyses or looks it up.
    static constexpr int maxTransientCacheEntries = 48;
    std::map<TransientCacheKey, TransientCacheEntry> transientOnsets;
    juce::uint64 transientCacheClock = 0;
    int transientAnalysisCount = 0;
};

} // namespace shooter
