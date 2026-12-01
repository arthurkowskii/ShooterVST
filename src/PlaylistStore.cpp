#include "PlaylistStore.h"
#include "TransientDetector.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace shooter
{

PlaylistStore::PlaylistStore (Engine& e) : engine (e)
{
    formats.registerBasicFormats();
    playlists.reserve ((size_t) maxPlaylists);

    for (int i = 0; i < numDefaultPlaylists; ++i)
    {
        Playlist playlist;
        playlist.name = defaultPlaylistNames[i];
        playlist.custom = false;
        playlist.laneId = i;
        playlists.push_back (std::move (playlist));
    }
}

bool PlaylistStore::isSupportedFile (const juce::File& file)
{
    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac" || ext == ".ogg";
}

bool PlaylistStore::isValidPlaylist (int playlist) const noexcept
{
    return juce::isPositiveAndBelow (playlist, (int) playlists.size());
}

int PlaylistStore::getNumPlaylists() const noexcept
{
    return (int) playlists.size();
}

juce::String PlaylistStore::getPlaylistName (int playlist) const
{
    return isValidPlaylist (playlist) ? playlists[(size_t) playlist].name : juce::String();
}

bool PlaylistStore::isCustomPlaylist (int playlist) const
{
    return isValidPlaylist (playlist) && playlists[(size_t) playlist].custom;
}

int PlaylistStore::getLaneId (int playlist) const
{
    return isValidPlaylist (playlist) ? playlists[(size_t) playlist].laneId : -1;
}

PlaylistMode PlaylistStore::getPlaylistMode (int playlist) const
{
    return isValidPlaylist (playlist) ? playlists[(size_t) playlist].mode
                                      : PlaylistMode::sequence;
}

bool PlaylistStore::setPlaylistMode (int playlist, PlaylistMode mode)
{
    if (! isValidPlaylist (playlist))
        return false;

    auto& list = playlists[(size_t) playlist];

    if (list.mode == mode)
        return true;

    list.mode = mode;
    engine.setLaneMode (list.laneId, mode);
    notify();
    return true;
}

int PlaylistStore::allocateLaneId() const
{
    std::array<bool, maxPlaylists> used {};

    for (const auto& playlist : playlists)
        if (juce::isPositiveAndBelow (playlist.laneId, maxPlaylists))
            used[(size_t) playlist.laneId] = true;

    for (int i = 0; i < maxPlaylists; ++i)
        if (! used[(size_t) i])
            return i;

    return -1;
}

int PlaylistStore::allocateSlotId (const Playlist& playlist) const
{
    std::array<bool, maxFxSlots> used {};

    for (const auto& slot : playlist.fxSlots)
        if (juce::isPositiveAndBelow (slot.id, maxFxSlots))
            used[(size_t) slot.id] = true;

    for (int i = 0; i < maxFxSlots; ++i)
        if (! used[(size_t) i])
            return i;

    return -1;
}

int PlaylistStore::getNumFiles (int playlist) const
{
    if (! isValidPlaylist (playlist))
        return 0;

    return (int) playlists[(size_t) playlist].entries.size();
}

const PlaylistEntry* PlaylistStore::getEntry (int playlist, int index) const
{
    if (! isValidPlaylist (playlist))
        return nullptr;

    const auto& list = playlists[(size_t) playlist].entries;

    if (! juce::isPositiveAndBelow (index, (int) list.size()))
        return nullptr;

    return &list[(size_t) index];
}

int PlaylistStore::getMissingCount (int playlist) const
{
    if (! isValidPlaylist (playlist))
        return 0;

    int count = 0;

    for (const auto& entry : playlists[(size_t) playlist].entries)
        if (entry.missing)
            ++count;

    return count;
}

juce::String PlaylistEditResult::errorCode (PlaylistEditError error)
{
    switch (error)
    {
        case PlaylistEditError::none: return {};
        case PlaylistEditError::invalidPlaylist: return "invalid-playlist";
        case PlaylistEditError::notCustom: return "not-custom";
        case PlaylistEditError::emptyName: return "empty-name";
        case PlaylistEditError::nameTooLong: return "name-too-long";
        case PlaylistEditError::duplicateName: return "duplicate-name";
        case PlaylistEditError::limitReached: return "limit-reached";
        case PlaylistEditError::failed: return "playlist-edit-failed";
    }

    return "playlist-edit-failed";
}

juce::String PlaylistEditResult::describe (PlaylistEditError error)
{
    switch (error)
    {
        case PlaylistEditError::none: return {};
        case PlaylistEditError::invalidPlaylist: return "Playlist not found";
        case PlaylistEditError::notCustom: return "Built-in playlists cannot be removed";
        case PlaylistEditError::emptyName: return "A playlist name is required";
        case PlaylistEditError::nameTooLong:
            return "Name must be " + juce::String (PlaylistStore::maxPlaylistNameLength)
                   + " characters or fewer";
        case PlaylistEditError::duplicateName: return "A playlist with this name already exists";
        case PlaylistEditError::limitReached:
            return "Limit reached: " + juce::String (maxPlaylists) + " playlists";
        case PlaylistEditError::failed: return "Playlist update failed";
    }

    return "Playlist update failed";
}

int PlaylistStore::addCustomPlaylist (const juce::String& name)
{
    const auto result = addCustomPlaylistChecked (name);
    return result.ok ? result.index : -1;
}

PlaylistEditResult PlaylistStore::addCustomPlaylistChecked (const juce::String& name)
{
    PlaylistEditResult result;

    if ((int) playlists.size() >= maxPlaylists)
    {
        result.error = PlaylistEditError::limitReached;
        return result;
    }

    const auto trimmed = name.trim();

    if (trimmed.isEmpty())
    {
        result.error = PlaylistEditError::emptyName;
        return result;
    }

    if (trimmed.length() > maxPlaylistNameLength)
    {
        result.error = PlaylistEditError::nameTooLong;
        return result;
    }

    for (const auto& playlist : playlists)
        if (playlist.name.equalsIgnoreCase (trimmed))
        {
            result.error = PlaylistEditError::duplicateName;
            return result;
        }

    const auto laneId = allocateLaneId();

    if (laneId < 0)
    {
        result.error = PlaylistEditError::limitReached;
        return result;
    }

    Playlist playlist;
    playlist.name = trimmed;
    playlist.custom = true;
    playlist.laneId = laneId;

    playlists.push_back (std::move (playlist));
    const auto index = (int) playlists.size() - 1;

    // Publish the new (empty) slot and chain before making it active so a hit
    // cannot see stale items or effects from a previously removed playlist.
    publish (index);
    publishChain (index);
    publishOrder();
    notify();

    result.ok = true;
    result.index = index;
    result.name = trimmed;
    return result;
}

bool PlaylistStore::renamePlaylist (int playlist, const juce::String& name)
{
    return renamePlaylistChecked (playlist, name).ok;
}

PlaylistEditResult PlaylistStore::renamePlaylistChecked (int playlist, const juce::String& name)
{
    PlaylistEditResult result;

    if (! isValidPlaylist (playlist))
    {
        result.error = PlaylistEditError::invalidPlaylist;
        return result;
    }

    const auto trimmed = name.trim();

    if (trimmed.isEmpty())
    {
        result.error = PlaylistEditError::emptyName;
        return result;
    }

    if (trimmed.length() > maxPlaylistNameLength)
    {
        result.error = PlaylistEditError::nameTooLong;
        return result;
    }

    for (int i = 0; i < (int) playlists.size(); ++i)
        if (i != playlist && playlists[(size_t) i].name.equalsIgnoreCase (trimmed))
        {
            result.error = PlaylistEditError::duplicateName;
            return result;
        }

    auto& target = playlists[(size_t) playlist];

    // The lane id is the routing identity; only the display name changes.
    target.name = trimmed;
    notify();

    result.ok = true;
    result.index = playlist;
    result.name = trimmed;
    return result;
}

bool PlaylistStore::removePlaylist (int playlist)
{
    if (! isCustomPlaylist (playlist))
        return false;

    const auto laneId = playlists[(size_t) playlist].laneId;

    // Release this lane first: its active voices are stopped and its DSP state
    // is reset by the audio thread. Remaining lanes keep their own lane ids,
    // so no tail or filter state can leak into the playlist that shifts down.
    engine.releaseLane (laneId);
    publishedFxTypes[(size_t) laneId].fill (EffectType::none);

    playlists.erase (playlists.begin() + playlist);

    publishAll();
    notify();
    return true;
}

std::shared_ptr<const Sample> PlaylistStore::decodeSample (const juce::File& file, juce::String& error)
{
    if (! file.existsAsFile())
    {
        error = "file not found";
        return {};
    }

    const auto cacheKey = file.getFullPathName();
    const auto cached = sampleCache.find (cacheKey);

    if (cached != sampleCache.end())
        return cached->second;

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
    {
        error = "unsupported or unreadable";
        return {};
    }

    const auto totalFrames = reader->lengthInSamples;

    if (totalFrames <= 0 || totalFrames > (juce::int64) reader->sampleRate * maxSampleSeconds)
    {
        error = totalFrames <= 0 ? "empty file" : "longer than 120 s";
        return {};
    }

    const auto channels = juce::jlimit (1, 2, (int) reader->numChannels);

    auto sample = std::make_shared<Sample>();
    sample->sourceSampleRate = reader->sampleRate > 0.0 ? reader->sampleRate : 44100.0;
    sample->name = file.getFileName();
    sample->path = file.getFullPathName();
    sample->buffer.setSize (channels, (int) totalFrames);
    sample->buffer.clear();

    if (! reader->read (&sample->buffer, 0, (int) totalFrames, 0, true, channels > 1))
    {
        error = "decode failed";
        return {};
    }

    sampleCache.emplace (cacheKey, sample);
    return sample;
}

PlaybackItem PlaylistStore::makeItem (const PlaylistEntry& entry) const
{
    PlaybackItem item;

    if (entry.sample == nullptr)
        return item;

    item.sample = entry.sample.get();

    auto trimStart = juce::jlimit (0.0, 1.0, entry.edit.start);
    auto trimEnd = juce::jlimit (0.0, 1.0, entry.edit.end);

    // Defensive: a corrupt or hand-edited state must never produce an
    // inverted trim range for the audio thread.
    if (trimEnd <= trimStart)
    {
        trimEnd = juce::jmin (1.0, trimStart + 1.0e-4);

        if (trimEnd <= trimStart)
            trimStart = juce::jmax (0.0, trimEnd - 1.0e-4);
    }

    item.trimStart = trimStart;
    item.trimEnd = trimEnd;
    item.tuneSemitones = entry.edit.tuneSemitones;
    item.pitchRatio = (float) std::pow (2.0, (double) entry.edit.tuneSemitones / 12.0);
    item.gainLinear = juce::Decibels::decibelsToGain (entry.edit.levelDb);
    item.reverse = entry.edit.reverse;
    item.invert = entry.edit.invert;
    item.swapChannels = entry.edit.swapChannels;
    item.legacyMono = entry.legacyMono;

    // Balance law: centre is unity. At -1 only the left side is audible.
    const auto pan = juce::jlimit (-1.0f, 1.0f, entry.edit.pan);
    item.panLeft = pan <= 0.0f ? 1.0f : 1.0f - pan;
    item.panRight = pan >= 0.0f ? 1.0f : 1.0f + pan;

    return item;
}

void PlaylistStore::refreshItem (PlaylistEntry& entry)
{
    entry.item = makeItem (entry);
}

void PlaylistStore::loadEntry (Playlist& playlist, const juce::String& path,
                               const EditSettings& edit, bool legacyMono)
{
    const juce::File file (path);

    PlaylistEntry entry;
    entry.file = file;
    entry.displayName = file.getFileName().isNotEmpty() ? file.getFileName() : path;
    entry.edit = edit;
    entry.legacyMono = legacyMono;

    if (! isSupportedFile (file))
    {
        entry.missing = true;
        entry.error = "unsupported format";
        playlist.entries.push_back (std::move (entry));
        return;
    }

    juce::String error;
    entry.sample = decodeSample (file, error);

    if (entry.sample == nullptr)
    {
        entry.missing = true;
        entry.error = error.isNotEmpty() ? error : "unreadable";
    }
    else
    {
        refreshItem (entry);
    }

    playlist.entries.push_back (std::move (entry));
}

int PlaylistStore::addFiles (int playlist, const juce::StringArray& paths)
{
    if (! isValidPlaylist (playlist))
        return 0;

    auto& list = playlists[(size_t) playlist].entries;
    int added = 0;

    for (const auto& path : paths)
    {
        const juce::File file (path);

        if (! isSupportedFile (file))
            continue;

        loadEntry (playlists[(size_t) playlist], path, EditSettings {}, false);
        ++added;
    }

    if (added > 0)
    {
        publish (playlist);
        notify();
    }

    return added;
}

void PlaylistStore::removeFile (int playlist, int index)
{
    if (! isValidPlaylist (playlist))
        return;

    auto& list = playlists[(size_t) playlist].entries;

    if (! juce::isPositiveAndBelow (index, (int) list.size()))
        return;

    list.erase (list.begin() + index);
    publish (playlist);
    notify();
}

void PlaylistStore::clear (int playlist)
{
    if (! isValidPlaylist (playlist))
        return;

    playlists[(size_t) playlist].entries.clear();
    publish (playlist);
    notify();
}

bool PlaylistStore::applyEdit (const std::vector<EntryRef>& refs, EditField field, double value)
{
    std::set<int> affected;

    for (const auto& ref : refs)
    {
        if (! isValidPlaylist (ref.playlist))
            continue;

        auto& list = playlists[(size_t) ref.playlist].entries;

        if (! juce::isPositiveAndBelow (ref.row, (int) list.size()))
            continue;

        auto& entry = list[(size_t) ref.row];
        auto& edit = entry.edit;

        double minimumGap = 1.0e-4;

        if (entry.sample != nullptr && entry.sample->buffer.getNumSamples() > 0)
            minimumGap = juce::jmax (1.0e-6, 1.0 / (double) entry.sample->buffer.getNumSamples());

        switch (field)
        {
            case EditField::TrimStart:
                edit.start = juce::jlimit (0.0, juce::jmax (0.0, edit.end - minimumGap), value);
                break;

            case EditField::TrimEnd:
                edit.end = juce::jlimit (juce::jmin (1.0, edit.start + minimumGap), 1.0, value);
                break;

            case EditField::Tune:
                edit.tuneSemitones = (float) juce::jlimit (-24.0, 24.0, value);
                break;

            case EditField::Pan:
                edit.pan = (float) juce::jlimit (-1.0, 1.0, value);
                break;

            case EditField::Level:
                edit.levelDb = (float) juce::jlimit (-60.0, 12.0, value);
                break;

            case EditField::Reverse:
                edit.reverse = value > 0.5;
                break;

            case EditField::Invert:
                edit.invert = value > 0.5;
                break;

            case EditField::Swap:
                edit.swapChannels = value > 0.5;

                // A v1 entry plays left-only for exact migration audio. Asking
                // for L/R swap is an explicit opt-in to native stereo.
                if (edit.swapChannels)
                    entry.legacyMono = false;
                break;

            default:
                break;
        }

        refreshItem (entry);
        affected.insert (ref.playlist);
    }

    if (affected.empty())
        return false;

    for (const auto playlist : affected)
        publish (playlist);

    notify();
    return true;
}

bool PlaylistStore::findNextTransientStart (EntryRef ref, double sensitivity, double& nextStart)
{
    const auto* entry = getEntry (ref.playlist, ref.row);

    if (entry == nullptr || entry->sample == nullptr)
        return false;

    const auto& sample = *entry->sample;
    const auto length = sample.buffer.getNumSamples();

    if (length <= 0)
        return false;

    const TransientCacheKey key { &sample, transientSensitivityLevel (sensitivity) };
    auto cached = transientOnsets.find (key);

    if (cached == transientOnsets.end())
    {
        auto analysis = analyseTransients (sample.buffer, sample.sourceSampleRate,
                                           makeTransientSettings (sensitivity));
        ++transientAnalysisCount;

        if ((int) transientOnsets.size() >= maxTransientCacheEntries)
            evictOldestTransientCacheEntry();

        TransientCacheEntry cacheEntry;
        cacheEntry.onsetFrames = std::move (analysis.onsetFrames);
        cached = transientOnsets.emplace (key, std::move (cacheEntry)).first;
    }

    cached->second.lastUse = ++transientCacheClock;

    const auto& onsets = cached->second.onsetFrames;

    // Same frame conversion as Engine::startVoice: floor for Start, ceil for
    // End. The search is strictly inside [startFrame, endFrame).
    const auto startFrame = juce::jlimit (0, length,
                                          (int) std::floor (entry->edit.start * (double) length));
    const auto endFrame = juce::jlimit (0, length,
                                        (int) std::ceil (entry->edit.end * (double) length));

    if (endFrame <= startFrame)
        return false;

    auto index = findNextOnsetIndex (onsets, startFrame, endFrame);

    while (index >= 0)
    {
        const auto onsetFrame = onsets[(size_t) index];

        // The half-sample offset maps back to onsetFrame under the engine's
        // floor(start * length) conversion, so repeated taps cannot land on the
        // same onset through floating-point rounding. It must still be strictly
        // inside the user's End.
        const auto candidate = ((double) onsetFrame + 0.5) / (double) length;

        if (candidate > entry->edit.start && candidate < entry->edit.end)
        {
            nextStart = candidate;
            return true;
        }

        index = findNextOnsetIndex (onsets, onsetFrame, endFrame);
    }

    return false;
}

void PlaylistStore::evictOldestTransientCacheEntry()
{
    if (transientOnsets.empty())
        return;

    auto oldest = transientOnsets.begin();

    for (auto it = transientOnsets.begin(); it != transientOnsets.end(); ++it)
        if (it->second.lastUse < oldest->second.lastUse)
            oldest = it;

    transientOnsets.erase (oldest);
}

void PlaylistStore::publish (int playlist)
{
    if (! isValidPlaylist (playlist))
        return;

    auto& list = playlists[(size_t) playlist];
    auto snapshot = std::make_shared<Snapshot>();

    for (const auto& entry : list.entries)
        if (entry.item.sample != nullptr)
            snapshot->items.push_back (entry.item);

    engine.setLaneOffsetMs (list.laneId, list.offsetMs);
    engine.setLaneMode (list.laneId, list.mode);
    engine.setPlaylist (list.laneId, std::move (snapshot));
}

void PlaylistStore::publishChain (int playlist)
{
    if (! isValidPlaylist (playlist))
        return;

    auto& list = playlists[(size_t) playlist];
    auto& published = publishedFxTypes[(size_t) juce::jlimit (0, maxPlaylists - 1, list.laneId)];

    FxChainSnapshot chain;
    uint32_t resetMask = 0;

    // Slots are addressed by their stable id; anything the new chain no longer
    // contains has its DSP state cleared by the audio thread.
    for (int id = 0; id < maxFxSlots; ++id)
    {
        const FxSlot* found = nullptr;

        for (const auto& slot : list.fxSlots)
            if (slot.id == id)
            {
                found = &slot;
                break;
            }

        if (found == nullptr)
        {
            if (published[(size_t) id] != EffectType::none)
            {
                resetMask |= (1u << (uint32_t) id);
                published[(size_t) id] = EffectType::none;
            }
        }
        else if (published[(size_t) id] != found->type)
        {
            resetMask |= (1u << (uint32_t) id);
            published[(size_t) id] = found->type;
        }
    }

    const auto count = juce::jmin ((int) list.fxSlots.size(), maxFxSlots);

    for (int i = 0; i < count; ++i)
    {
        const auto& slot = list.fxSlots[(size_t) i];
        auto& target = chain.slots[(size_t) i];
        target.stateIndex = juce::jlimit (0, maxFxSlots - 1, slot.id);
        target.type = slot.type;
        target.bypassed = slot.bypassed;
        target.modelVersion = slot.modelVersion;
        target.params = slot.params;
    }

    chain.count = count;
    engine.setLaneChain (list.laneId, chain, resetMask);
}

void PlaylistStore::publishOrder()
{
    int ids[maxPlaylists];

    for (int i = 0; i < (int) playlists.size(); ++i)
        ids[i] = playlists[(size_t) i].laneId;

    engine.setLaneOrder (ids, (int) playlists.size());
}

void PlaylistStore::publishAll()
{
    for (int p = 0; p < (int) playlists.size(); ++p)
    {
        publish (p);
        publishChain (p);
        engine.setLaneMix (playlists[(size_t) p].laneId,
                           playlists[(size_t) p].volumeDb,
                           playlists[(size_t) p].pan);
    }

    publishOrder();
}

void PlaylistStore::resetEngineLanes()
{
    for (int lane = 0; lane < maxPlaylists; ++lane)
        engine.releaseLane (lane);

    for (auto& types : publishedFxTypes)
        types.fill (EffectType::none);
}

float PlaylistStore::getPlaylistVolumeDb (int playlist) const
{
    return isValidPlaylist (playlist) ? playlists[(size_t) playlist].volumeDb : 0.0f;
}

float PlaylistStore::getPlaylistPan (int playlist) const
{
    return isValidPlaylist (playlist) ? playlists[(size_t) playlist].pan : 0.0f;
}

bool PlaylistStore::setPlaylistVolume (int playlist, float db)
{
    if (! isValidPlaylist (playlist))
        return false;

    auto& list = playlists[(size_t) playlist];
    const auto value = juce::jlimit (-60.0f, 12.0f, std::isfinite (db) ? db : 0.0f);

    if (std::abs (value - list.volumeDb) < 0.001f)
        return false;

    list.volumeDb = value;
    engine.setLaneMix (list.laneId, list.volumeDb, list.pan);
    notify();
    return true;
}

bool PlaylistStore::setPlaylistPan (int playlist, float pan)
{
    if (! isValidPlaylist (playlist))
        return false;

    auto& list = playlists[(size_t) playlist];
    const auto value = juce::jlimit (-1.0f, 1.0f, std::isfinite (pan) ? pan : 0.0f);

    if (std::abs (value - list.pan) < 0.001f)
        return false;

    list.pan = value;
    engine.setLaneMix (list.laneId, list.volumeDb, list.pan);
    notify();
    return true;
}

double PlaylistStore::getPlaylistOffsetMs (int playlist) const
{
    return isValidPlaylist (playlist) ? playlists[(size_t) playlist].offsetMs : 0.0;
}

bool PlaylistStore::setPlaylistOffsetMs (int playlist, double milliseconds)
{
    if (! isValidPlaylist (playlist) || ! std::isfinite (milliseconds))
        return false;

    auto& list = playlists[(size_t) playlist];
    const auto value = juce::jlimit (0.0, 3000.0, milliseconds);

    if (std::abs (value - list.offsetMs) < 1.0e-9)
        return false;

    list.offsetMs = value;
    engine.setLaneOffsetMs (list.laneId, list.offsetMs);
    notify();
    return true;
}

int PlaylistStore::getNumFxSlots (int playlist) const
{
    return isValidPlaylist (playlist) ? (int) playlists[(size_t) playlist].fxSlots.size() : 0;
}

const FxSlot* PlaylistStore::getFxSlot (int playlist, int orderIndex) const
{
    if (! isValidPlaylist (playlist))
        return nullptr;

    const auto& slots = playlists[(size_t) playlist].fxSlots;
    return juce::isPositiveAndBelow (orderIndex, (int) slots.size())
               ? &slots[(size_t) orderIndex] : nullptr;
}

const FxSlot* PlaylistStore::getFxSlotById (int playlist, int slotId) const
{
    if (! isValidPlaylist (playlist))
        return nullptr;

    for (const auto& slot : playlists[(size_t) playlist].fxSlots)
        if (slot.id == slotId)
            return &slot;

    return nullptr;
}

int PlaylistStore::getFxSlotOrder (int playlist, int slotId) const
{
    if (! isValidPlaylist (playlist))
        return -1;

    const auto& slots = playlists[(size_t) playlist].fxSlots;

    for (int i = 0; i < (int) slots.size(); ++i)
        if (slots[(size_t) i].id == slotId)
            return i;

    return -1;
}

bool PlaylistStore::addFxSlot (int playlist, EffectType type)
{
    if (! isValidPlaylist (playlist) || type == EffectType::none)
        return false;

    auto& list = playlists[(size_t) playlist];

    if ((int) list.fxSlots.size() >= maxFxSlots)
        return false;

    const auto slotId = allocateSlotId (list);

    if (slotId < 0)
        return false;

    FxSlot slot;
    slot.id = slotId;
    slot.type = type;
    slot.bypassed = false;
    slot.modelVersion = type == EffectType::disperser ? 1 : 0;

    const auto& descriptor = getEffectDescriptorForModel (type, slot.modelVersion);

    for (int i = 0; i < descriptor.numParams; ++i)
        slot.params[(size_t) i] = descriptor.params[(size_t) i].defaultValue;

    list.fxSlots.push_back (slot);
    publishChain (playlist);
    notify();
    return true;
}

bool PlaylistStore::removeFxSlot (int playlist, int slotId)
{
    if (! isValidPlaylist (playlist))
        return false;

    auto& slots = playlists[(size_t) playlist].fxSlots;

    for (auto it = slots.begin(); it != slots.end(); ++it)
        if (it->id == slotId)
        {
            slots.erase (it);
            publishChain (playlist);
            notify();
            return true;
        }

    return false;
}

bool PlaylistStore::moveFxSlot (int playlist, int slotId, int direction)
{
    if (! isValidPlaylist (playlist) || (direction != -1 && direction != 1))
        return false;

    auto& slots = playlists[(size_t) playlist].fxSlots;

    for (int i = 0; i < (int) slots.size(); ++i)
        if (slots[(size_t) i].id == slotId)
        {
            const auto target = i + direction;

            if (! juce::isPositiveAndBelow (target, (int) slots.size()))
                return false;

            std::swap (slots[(size_t) i], slots[(size_t) target]);
            publishChain (playlist);
            notify();
            return true;
        }

    return false;
}

bool PlaylistStore::setFxBypass (int playlist, int slotId, bool bypassed)
{
    if (! isValidPlaylist (playlist))
        return false;

    for (auto& slot : playlists[(size_t) playlist].fxSlots)
        if (slot.id == slotId)
        {
            if (slot.bypassed == bypassed)
                return false;

            slot.bypassed = bypassed;
            publishChain (playlist);
            notify();
            return true;
        }

    return false;
}

bool PlaylistStore::setFxParam (int playlist, int slotId, int paramIndex, float value)
{
    if (! isValidPlaylist (playlist))
        return false;

    for (auto& slot : playlists[(size_t) playlist].fxSlots)
        if (slot.id == slotId)
        {
            const auto& descriptor = getEffectDescriptorForModel (slot.type, slot.modelVersion);

            if (! juce::isPositiveAndBelow (paramIndex, descriptor.numParams))
                return false;

            const auto clamped = clampEffectParamForModel (slot.type, slot.modelVersion,
                                                           paramIndex, value);

            if (std::abs (clamped - slot.params[(size_t) paramIndex]) < 1.0e-6f)
                return false;

            slot.params[(size_t) paramIndex] = clamped;
            publishChain (playlist);
            notify();
            return true;
        }

    return false;
}

void PlaylistStore::notify()
{
    if (onChanged != nullptr)
        onChanged();
}

juce::ValueTree PlaylistStore::createState() const
{
    juce::ValueTree root ("PLAYLISTS");
    root.setProperty ("version", 3, nullptr);
    root.setProperty ("count", (int) playlists.size(), nullptr);

    for (int p = 0; p < (int) playlists.size(); ++p)
    {
        const auto& playlist = playlists[(size_t) p];

        juce::ValueTree list ("PLAYLIST");
        list.setProperty ("index", p, nullptr);
        list.setProperty ("name", playlist.name, nullptr);
        list.setProperty ("custom", playlist.custom ? 1 : 0, nullptr);
        list.setProperty ("laneId", playlist.laneId, nullptr);
        list.setProperty ("volumeDb", (double) playlist.volumeDb, nullptr);
        list.setProperty ("pan", (double) playlist.pan, nullptr);
        list.setProperty ("offsetMs", playlist.offsetMs, nullptr);
        list.setProperty ("mode", playlist.mode == PlaylistMode::random ? "random" : "sequence",
                          nullptr);

        for (const auto& entry : playlist.entries)
        {
            if (entry.file == juce::File())
                continue;

            juce::ValueTree file ("FILE");
            file.setProperty ("path", entry.file.getFullPathName(), nullptr);
            file.setProperty ("start", entry.edit.start, nullptr);
            file.setProperty ("end", entry.edit.end, nullptr);
            file.setProperty ("tune", (double) entry.edit.tuneSemitones, nullptr);
            file.setProperty ("pan", (double) entry.edit.pan, nullptr);
            file.setProperty ("levelDb", (double) entry.edit.levelDb, nullptr);
            file.setProperty ("reverse", entry.edit.reverse ? 1 : 0, nullptr);
            file.setProperty ("invert", entry.edit.invert ? 1 : 0, nullptr);
            file.setProperty ("swap", entry.edit.swapChannels ? 1 : 0, nullptr);
            file.setProperty ("legacyMono", entry.legacyMono ? 1 : 0, nullptr);
            list.addChild (file, -1, nullptr);
        }

        for (const auto& slot : playlist.fxSlots)
        {
            juce::ValueTree fx ("FXSLOT");
            fx.setProperty ("id", slot.id, nullptr);
            fx.setProperty ("type", getEffectDescriptor (slot.type).id, nullptr);
            fx.setProperty ("bypass", slot.bypassed ? 1 : 0, nullptr);
            fx.setProperty ("model", slot.modelVersion, nullptr);

            for (int i = 0; i < maxEffectParams; ++i)
                fx.setProperty (juce::Identifier ("p" + juce::String (i)),
                                (double) slot.params[(size_t) i], nullptr);

            list.addChild (fx, -1, nullptr);
        }

        root.addChild (list, -1, nullptr);
    }

    return root;
}

bool PlaylistStore::restoreState (const juce::ValueTree& playlistsTree)
{
    std::vector<Playlist> restored;
    restored.reserve ((size_t) maxPlaylists);

    auto addDefault = [&restored] (const juce::String& name)
    {
        Playlist playlist;
        playlist.name = name;
        playlist.custom = false;
        playlist.laneId = -1; // assigned after every playlist is known
        restored.push_back (std::move (playlist));
    };

    for (int i = 0; i < numDefaultPlaylists; ++i)
        addDefault (defaultPlaylistNames[i]);

    auto resetToDefaults = [this]()
    {
        std::vector<Playlist> defaults;
        defaults.reserve ((size_t) maxPlaylists);

        for (int i = 0; i < numDefaultPlaylists; ++i)
        {
            Playlist playlist;
            playlist.name = defaultPlaylistNames[i];
            playlist.custom = false;
            playlist.laneId = i;
            defaults.push_back (std::move (playlist));
        }

        playlists = std::move (defaults);
        resetEngineLanes();
        publishAll();
        notify();
    };

    if (! playlistsTree.isValid())
    {
        resetToDefaults();
        return true;
    }

    if (! playlistsTree.hasType ("PLAYLISTS"))
        return false; // wrong root: leave the current kit untouched

    const auto version = (int) playlistsTree.getProperty ("version", 1);

    auto uniqueName = [&restored] (const juce::String& requested)
    {
        auto base = requested.trim();

        if (base.isEmpty())
            base = "Custom";

        if (base.length() > maxPlaylistNameLength)
            base = base.substring (0, maxPlaylistNameLength).trim();

        auto exists = [&restored] (const juce::String& candidate)
        {
            for (const auto& playlist : restored)
                if (playlist.name.equalsIgnoreCase (candidate))
                    return true;

            return false;
        };

        if (! exists (base))
            return base;

        for (int suffix = 2; suffix < 1000; ++suffix)
        {
            const auto tail = " " + juce::String (suffix);
            auto candidate = base.substring (0, maxPlaylistNameLength - tail.length()).trim() + tail;

            if (! exists (candidate))
                return candidate;
        }

        return base;
    };

    auto readEdit = [] (const juce::ValueTree& fileTree)
    {
        EditSettings edit;
        edit.start = juce::jlimit (0.0, 1.0, (double) fileTree.getProperty ("start", 0.0));
        edit.end = juce::jlimit (0.0, 1.0, (double) fileTree.getProperty ("end", 1.0));
        edit.tuneSemitones = (float) juce::jlimit (-24.0, 24.0, (double) fileTree.getProperty ("tune", 0.0));
        edit.pan = (float) juce::jlimit (-1.0, 1.0, (double) fileTree.getProperty ("pan", 0.0));
        edit.levelDb = (float) juce::jlimit (-60.0, 12.0, (double) fileTree.getProperty ("levelDb", 0.0));
        edit.reverse = (int) fileTree.getProperty ("reverse", 0) != 0;
        edit.invert = (int) fileTree.getProperty ("invert", 0) != 0;
        edit.swapChannels = (int) fileTree.getProperty ("swap", 0) != 0;

        if (! std::isfinite (edit.start) || ! std::isfinite (edit.end))
            edit = EditSettings {};

        if (edit.end <= edit.start)
            edit.end = juce::jmin (1.0, edit.start + 1.0e-4);

        return edit;
    };

    auto readRack = [] (Playlist& target, const juce::ValueTree& listTree)
    {
        std::array<bool, maxFxSlots> used {};

        for (const auto& fxTree : listTree)
        {
            if (! fxTree.hasType ("FXSLOT") || (int) target.fxSlots.size() >= maxFxSlots)
                continue;

            const auto type = effectTypeFromId (fxTree.getProperty ("type").toString());

            if (type == EffectType::none)
                continue;

            FxSlot slot;
            slot.type = type;
            slot.bypassed = (int) fxTree.getProperty ("bypass", 0) != 0;
            slot.modelVersion = type == EffectType::disperser
                                    ? juce::jlimit (0, 1, (int) fxTree.getProperty ("model", 0)) : 0;

            auto id = (int) fxTree.getProperty ("id", -1);

            if (! juce::isPositiveAndBelow (id, maxFxSlots) || used[(size_t) id])
            {
                id = -1;

                for (int candidate = 0; candidate < maxFxSlots; ++candidate)
                    if (! used[(size_t) candidate])
                    {
                        id = candidate;
                        break;
                    }
            }

            if (id < 0)
                continue;

            used[(size_t) id] = true;
            slot.id = id;

            const auto& descriptor = getEffectDescriptorForModel (type, slot.modelVersion);

            for (int i = 0; i < maxEffectParams; ++i)
                slot.params[(size_t) i] = descriptor.numParams > i
                                              ? descriptor.params[(size_t) i].defaultValue : 0.0f;

            for (int i = 0; i < descriptor.numParams; ++i)
                slot.params[(size_t) i] = clampEffectParamForModel (
                    type, slot.modelVersion, i, (float) (double) fxTree.getProperty (
                        juce::Identifier ("p" + juce::String (i)),
                        (double) descriptor.params[(size_t) i].defaultValue));

            target.fxSlots.push_back (slot);
        }
    };

    if (version >= 2)
    {
        int childIndex = 0;

        for (const auto& listTree : playlistsTree)
        {
            if (! listTree.hasType ("PLAYLIST"))
                continue;

            if (childIndex < numDefaultPlaylists)
            {
                auto& target = restored[(size_t) childIndex];
                ++childIndex;

                // Base lanes keep their identity but their display name is
                // user-editable; a stored name replaces the default.
                const auto storedName = listTree.getProperty ("name", target.name).toString().trim();

                if (storedName.isNotEmpty())
                    target.name = storedName;

                for (const auto& fileTree : listTree)
                {
                    if (! fileTree.hasType ("FILE"))
                        continue;

                    const auto edit = readEdit (fileTree);
                    const auto legacyMono = (int) fileTree.getProperty ("legacyMono", 0) != 0;
                    loadEntry (target, fileTree.getProperty ("path").toString(), edit, legacyMono);
                }

                continue;
            }

            if ((int) restored.size() >= maxPlaylists)
                break;

            Playlist playlist;
            playlist.name = listTree.getProperty ("name", "Custom").toString().trim();

            if (playlist.name.isEmpty())
                playlist.name = "Custom";

            playlist.custom = true;
            playlist.laneId = -1;

            for (const auto& fileTree : listTree)
            {
                if (! fileTree.hasType ("FILE"))
                    continue;

                const auto edit = readEdit (fileTree);
                const auto legacyMono = (int) fileTree.getProperty ("legacyMono", 0) != 0;
                loadEntry (playlist, fileTree.getProperty ("path").toString(), edit, legacyMono);
            }

            restored.push_back (std::move (playlist));
        }

        if (version >= 3)
        {
            int index = 0;

            for (const auto& listTree : playlistsTree)
            {
                if (! listTree.hasType ("PLAYLIST"))
                    continue;

                if (! juce::isPositiveAndBelow (index, (int) restored.size()))
                    break;

                auto& target = restored[(size_t) index];
                target.laneId = (int) listTree.getProperty ("laneId", -1);
                target.volumeDb = juce::jlimit (-60.0f, 12.0f,
                                                (float) (double) listTree.getProperty ("volumeDb", 0.0));
                target.pan = juce::jlimit (-1.0f, 1.0f,
                                           (float) (double) listTree.getProperty ("pan", 0.0));

                const auto restoredOffset = (double) listTree.getProperty ("offsetMs", 0.0);
                target.offsetMs = std::isfinite (restoredOffset)
                                      ? juce::jlimit (0.0, 3000.0, restoredOffset) : 0.0;

                target.mode = listTree.getProperty ("mode", "sequence").toString()
                                      .equalsIgnoreCase ("random")
                                  ? PlaylistMode::random : PlaylistMode::sequence;

                if (! std::isfinite (target.volumeDb))
                    target.volumeDb = 0.0f;

                if (! std::isfinite (target.pan))
                    target.pan = 0.0f;

                readRack (target, listTree);
                ++index;
            }
        }
    }
    else
    {
        // v1 states used a numeric index per playlist, had no names and stored
        // no edit settings. They migrate to neutral settings and channel-0-only
        // playback so their audio is bit-identical to v0.1.
        for (int p = 0; p < numDefaultPlaylists; ++p)
            for (const auto& listTree : playlistsTree)
            {
                if (! listTree.hasType ("PLAYLIST"))
                    continue;

                if ((int) listTree.getProperty ("index", -1) != p)
                    continue;

                for (const auto& fileTree : listTree)
                {
                    if (! fileTree.hasType ("FILE"))
                        continue;

                    const juce::String path = fileTree.getProperty ("path").toString();

                    if (path.isEmpty())
                        continue;

                    loadEntry (restored[(size_t) p], path, EditSettings {}, true);
                }
            }
    }

    // Resolve every name after all stored names are known. Clearing the
    // placeholders first lets a legitimate swap (lane 0 renamed to the old
    // lane 1 name and vice versa) survive, while still repairing duplicates.
    std::vector<juce::String> requestedNames;
    requestedNames.reserve (restored.size());

    for (const auto& playlist : restored)
        requestedNames.push_back (playlist.name);

    for (auto& playlist : restored)
        playlist.name.clear();

    for (int i = 0; i < (int) restored.size(); ++i)
        restored[(size_t) i].name = uniqueName (requestedNames[(size_t) i]);

    // Assign stable lane ids. Older states have none; duplicates and gaps are
    // repaired here so every lane has a unique routing/state index.
    std::array<bool, maxPlaylists> usedLanes {};

    for (auto& playlist : restored)
    {
        if (juce::isPositiveAndBelow (playlist.laneId, maxPlaylists)
            && ! usedLanes[(size_t) playlist.laneId])
        {
            usedLanes[(size_t) playlist.laneId] = true;
        }
        else
        {
            playlist.laneId = -1;
        }
    }

    for (auto& playlist : restored)
    {
        if (playlist.laneId >= 0)
            continue;

        for (int candidate = 0; candidate < maxPlaylists; ++candidate)
            if (! usedLanes[(size_t) candidate])
            {
                usedLanes[(size_t) candidate] = true;
                playlist.laneId = candidate;
                break;
            }
    }

    playlists = std::move (restored);
    resetEngineLanes();
    publishAll();
    notify();
    return true;
}

} // namespace shooter
