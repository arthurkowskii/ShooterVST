#pragma once

#include "Dsp.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace shooter
{
constexpr int numDefaultPlaylists = 4;
constexpr int maxPlaylists = 16;

extern const char* const defaultPlaylistNames[numDefaultPlaylists];

/** One decoded audio file. Immutable once published to the engine.

    Files keep their native channel count (1 or 2). Mono files are stored with a
    single channel; the engine duplicates channel 0 to both outputs.
*/
struct Sample
{
    juce::AudioBuffer<float> buffer;
    double sourceSampleRate = 48000.0;
    juce::String name;
    juce::String path;

    bool isStereo() const noexcept { return buffer.getNumChannels() > 1; }

    double lengthSeconds() const noexcept
    {
        return sourceSampleRate > 0.0 ? (double) buffer.getNumSamples() / sourceSampleRate : 0.0;
    }
};

/** Non-destructive per-entry playback settings.

    Trim is normalised 0..1 so it survives any future sample-rate handling. Pan
    uses a balance law (centre = unity), gains are pre-computed on the message
    thread. This struct is trivially copyable: the audio thread copies it into a
    voice at trigger time, so later edits cannot affect a running voice and no
    snapshot pointer is retained by the callback.
*/
struct PlaybackItem
{
    const Sample* sample = nullptr;
    double trimStart = 0.0;
    double trimEnd = 1.0;
    float tuneSemitones = 0.0f;
    float pitchRatio = 1.0f; // pre-computed 2^(semitones/12); no pow in the callback
    float gainLinear = 1.0f;
    float panLeft = 1.0f;
    float panRight = 1.0f;
    bool reverse = false;
    bool invert = false;
    bool swapChannels = false;
    bool legacyMono = false;
};

/** An immutable list of playback items handed to the audio thread. */
struct Snapshot
{
    std::vector<PlaybackItem> items;
};

/** Real-time sample player and per-lane mixer for up to 16 playlists.

    Routing: each voice writes into its own lane's preallocated stereo buffer;
    the lane's insert chain processes that buffer; lane volume/pan then sums the
    lane into the master bus, where the global gain is applied.

    Thread model: prepare(), set*(), releaseLane(), collectGarbage() are message
    thread calls. process() is audio thread only and performs no allocation,
    locking or file I/O. Chain and lane-order snapshots use fixed triple buffers
    with an audio-thread acknowledgement, so nothing is freed in the callback and
    no timer-based reclamation is involved for chain changes.
*/
class Engine
{
public:
    static constexpr int maxVoices = 128;
    static constexpr int maxHeldNotes = 16;

    Engine();

    void prepare (double sampleRate, int maximumBlockSize);
    void reset();

    void setPlaylist (int lane, std::shared_ptr<const Snapshot> snapshot);
    void setNumActivePlaylists (int count) noexcept;
    int getNumActivePlaylists() const noexcept;

    /** Ordered list of active lane ids (playlist order). Safe to call while
        audio runs; the audio thread reads one immutable snapshot per chunk. */
    void setLaneOrder (const int* laneIds, int count) noexcept;

    /** Publishes a lane's insert chain. `resetMask` bits identify slots whose
        DSP state must be cleared (removed or retyped slots). */
    void setLaneChain (int lane, const FxChainSnapshot& chain, uint32_t resetMask) noexcept;

    /** Lane volume in dB (centre/unity at 0) and balance pan (-1..1). */
    void setLaneMix (int lane, float volumeDb, float pan) noexcept;

    /** Stops this lane's voices, clears its snapshot and resets its DSP. Other
        lanes keep their voices and their FX state. */
    void releaseLane (int lane) noexcept;

    void collectGarbage();

    void setRepeatEnabled (bool shouldRepeat) noexcept;
    void setRateHz (float hz) noexcept;
    void setGainDb (float db) noexcept;

    /** Message-thread UI gate; consumed only by the audio callback. Uses an
        internal note identity outside MIDI's 0..127 range. */
    void setPreviewHeld (bool held) noexcept { previewRequested.store (held); }

    void process (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi);

    // Introspection for tests / diagnostics (safe outside the callback).
    int getActiveVoiceCount() const noexcept;
    uint32_t getPlayhead (int lane) const noexcept;
    float getLaneVolumeDb (int lane) const noexcept;
    float getLanePan (int lane) const noexcept;
    bool isLaneChainSlotActive (int lane, int slot) const noexcept;

private:
    struct Voice
    {
        PlaybackItem item;
        int lane = 0;
        double position = 0.0;
        double increment = 1.0;
        int startFrame = 0;
        int endFrame = 0;
        bool active = false;
    };

    struct HeldNote
    {
        int note = -1;
        bool active = false;
        bool repeating = false;
        double samplesToNextHit = 0.0;
    };

    struct OrderSnapshot
    {
        int count = numDefaultPlaylists;
        std::array<int, maxPlaylists> ids {};
    };

    struct LaneRuntime
    {
        std::shared_ptr<const Snapshot> snapshot;
        uint32_t nextIndex = 0;

        std::array<FxChainSnapshot, 3> chains {};
        std::atomic<int> publishedChain { 0 };
        std::atomic<int> inUseChain { 0 };
        std::atomic<uint32_t> resetMask { 0 };

        std::atomic<float> volumeDb { 0.0f };
        std::atomic<float> pan { 0.0f };

        juce::LinearSmoothedValue<float> gainL;
        juce::LinearSmoothedValue<float> gainR;

        std::array<EffectState, maxFxSlots> fxStates;
    };

    void publishOrder (const int* ids, int count) noexcept;
    void handleMessage (const juce::MidiMessage& message, int sampleOffset);
    void noteOn (int note);
    void noteOff (int note);
    void triggerHit();
    void startVoice (const PlaybackItem& item, int lane);
    void advanceHeldNotes();
    void applyLaneResetRequests() noexcept;
    void processChunk (juce::AudioBuffer<float>& buffer, int startSample, int numSamples,
                       const juce::MidiBuffer& midi, juce::MidiBufferIterator& event,
                       juce::MidiBufferIterator& eventEnd);
    double currentIntervalSamples() const noexcept;

    double sampleRate = 48000.0;
    int maxBlockSize = 0;

    std::array<LaneRuntime, maxPlaylists> lanes;
    std::array<Voice, maxVoices> voices;
    std::array<HeldNote, maxHeldNotes> heldNotes;
    int voiceCursor = 0;
    int heldCursor = 0;

    std::array<OrderSnapshot, 3> orderBuffers;
    std::atomic<int> orderPublishedIndex { 0 };
    std::atomic<int> orderInUseIndex { 0 };
    std::atomic<bool> explicitOrder { false };

    std::atomic<int> activePlaylists { numDefaultPlaylists };
    std::atomic<bool> previewRequested { false };
    bool previewActive = false;
    std::atomic<bool> repeatEnabled { true };
    std::atomic<float> rateHz { 8.0f };
    std::atomic<float> gainDb { 0.0f };
    std::atomic<uint32_t> killLaneMask { 0 };

    juce::LinearSmoothedValue<float> gainSmoother;

    std::array<juce::AudioBuffer<float>, maxPlaylists> laneBuffers;

    // Old snapshots are parked here and released on the message thread so the
    // callback never frees the vector it just stopped reading.
    std::vector<std::pair<uint32_t, std::shared_ptr<const Snapshot>>> retired;
};

} // namespace shooter
