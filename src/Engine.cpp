#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace shooter
{
const char* const defaultPlaylistNames[numDefaultPlaylists] = { "Transient", "Kick", "Mech", "Tail" };

namespace
{
void panGains (float pan, float& left, float& right) noexcept
{
    const auto p = juce::jlimit (-1.0f, 1.0f, pan);
    left = p <= 0.0f ? 1.0f : 1.0f - p;
    right = p >= 0.0f ? 1.0f : 1.0f + p;
}
} // namespace

Engine::Engine()
{
    gainSmoother.setCurrentAndTargetValue (1.0f);

    for (int lane = 0; lane < maxPlaylists; ++lane)
    {
        lanes[(size_t) lane].gainL.setCurrentAndTargetValue (1.0f);
        lanes[(size_t) lane].gainR.setCurrentAndTargetValue (1.0f);

        for (auto& state : lanes[(size_t) lane].fxStates)
            prepareEffect (state, 48000.0);
    }

    for (int i = 0; i < maxPlaylists; ++i)
    {
        orderBuffers[0].ids[(size_t) i] = i;
        orderBuffers[1].ids[(size_t) i] = i;
        orderBuffers[2].ids[(size_t) i] = i;
    }
}

void Engine::prepare (double newSampleRate, int maximumBlockSize)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    maxBlockSize = juce::jmax (32, maximumBlockSize);

    gainSmoother.reset (sampleRate, 0.01);
    gainSmoother.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (gainDb.load()));

    for (auto& lane : lanes)
    {
        lane.gainL.reset (sampleRate, 0.02);
        lane.gainR.reset (sampleRate, 0.02);

        const auto volume = juce::Decibels::decibelsToGain (juce::jlimit (-60.0f, 12.0f, lane.volumeDb.load()));
        float left = 1.0f, right = 1.0f;
        panGains (lane.pan.load(), left, right);
        lane.gainL.setCurrentAndTargetValue (volume * left);
        lane.gainR.setCurrentAndTargetValue (volume * right);

        for (auto& state : lane.fxStates)
            prepareEffect (state, sampleRate);

        lane.resetMask.store (0, std::memory_order_relaxed);
        lane.publishedChain.store (0, std::memory_order_relaxed);
        lane.inUseChain.store (0, std::memory_order_relaxed);
        lane.chains[0] = FxChainSnapshot {};
        lane.chains[1] = FxChainSnapshot {};
        lane.chains[2] = FxChainSnapshot {};
    }

    for (auto& buffer : laneBuffers)
        buffer.setSize (2, maxBlockSize, false, false, true);

    killLaneMask.store (0);

    if (! explicitOrder.load())
    {
        int identity[maxPlaylists];

        for (int i = 0; i < maxPlaylists; ++i)
            identity[i] = i;

        publishOrder (identity, activePlaylists.load());
    }

    reset();
}

void Engine::reset()
{
    previewRequested.store (false);
    previewActive = false;
    for (auto& v : voices)
        v = Voice {};

    for (auto& n : heldNotes)
        n = HeldNote {};

    for (auto& lane : lanes)
    {
        for (auto& state : lane.fxStates)
            resetEffect (state);

        lane.nextIndex = 0;
    }

    for (auto& buffer : laneBuffers)
        buffer.clear();

    voiceCursor = 0;
    heldCursor = 0;
}

void Engine::publishOrder (const int* ids, int count) noexcept
{
    const auto published = orderPublishedIndex.load (std::memory_order_acquire);
    const auto inUse = orderInUseIndex.load (std::memory_order_acquire);

    int write = -1;

    for (int i = 0; i < 3; ++i)
        if (i != published && i != inUse)
        {
            write = i;
            break;
        }

    if (write < 0)
        write = (published + 1) % 3;

    auto& snapshot = orderBuffers[(size_t) write];
    snapshot.count = juce::jlimit (0, maxPlaylists, count);

    for (int i = 0; i < snapshot.count; ++i)
        snapshot.ids[(size_t) i] = juce::jlimit (0, maxPlaylists - 1, ids[i]);

    orderPublishedIndex.store (write, std::memory_order_release);
}

void Engine::setLaneOrder (const int* laneIds, int count) noexcept
{
    explicitOrder.store (true);
    publishOrder (laneIds, count);
    activePlaylists.store (juce::jlimit (0, maxPlaylists, count), std::memory_order_relaxed);
}

void Engine::setPlaylist (int lane, std::shared_ptr<const Snapshot> snapshot)
{
    if (! juce::isPositiveAndBelow (lane, maxPlaylists))
        return;

    auto& slot = lanes[(size_t) lane];
    auto old = std::atomic_load_explicit (&slot.snapshot, std::memory_order_acquire);
    std::atomic_store_explicit (&slot.snapshot, std::move (snapshot), std::memory_order_release);

    if (old != nullptr)
        retired.emplace_back (juce::Time::getMillisecondCounter(), std::move (old));
}

void Engine::setNumActivePlaylists (int count) noexcept
{
    const auto clamped = juce::jlimit (0, maxPlaylists, count);
    activePlaylists.store (clamped, std::memory_order_relaxed);

    if (! explicitOrder.load())
    {
        int identity[maxPlaylists];

        for (int i = 0; i < maxPlaylists; ++i)
            identity[i] = i;

        publishOrder (identity, clamped);
    }
}

int Engine::getNumActivePlaylists() const noexcept
{
    return activePlaylists.load (std::memory_order_relaxed);
}

void Engine::setLaneChain (int lane, const FxChainSnapshot& chain, uint32_t resetMask) noexcept
{
    if (! juce::isPositiveAndBelow (lane, maxPlaylists))
        return;

    auto& runtime = lanes[(size_t) lane];
    const auto published = runtime.publishedChain.load (std::memory_order_acquire);
    const auto inUse = runtime.inUseChain.load (std::memory_order_acquire);

    int write = -1;

    for (int i = 0; i < 3; ++i)
        if (i != published && i != inUse)
        {
            write = i;
            break;
        }

    if (write < 0)
        write = (published + 1) % 3;

    runtime.chains[(size_t) write] = chain;

    if (resetMask != 0)
        runtime.resetMask.fetch_or (resetMask, std::memory_order_release);

    runtime.publishedChain.store (write, std::memory_order_release);
}

void Engine::setLaneMix (int lane, float volumeDb, float pan) noexcept
{
    if (! juce::isPositiveAndBelow (lane, maxPlaylists))
        return;

    lanes[(size_t) lane].volumeDb.store (juce::jlimit (-60.0f, 12.0f, volumeDb), std::memory_order_relaxed);
    lanes[(size_t) lane].pan.store (juce::jlimit (-1.0f, 1.0f, pan), std::memory_order_relaxed);
}

void Engine::releaseLane (int lane) noexcept
{
    if (! juce::isPositiveAndBelow (lane, maxPlaylists))
        return;

    auto& runtime = lanes[(size_t) lane];
    std::atomic_store_explicit (&runtime.snapshot, std::shared_ptr<const Snapshot> {},
                                std::memory_order_release);

    // The audio thread performs the actual voice kill and DSP reset, so the
    // message thread never writes callback-owned state.
    killLaneMask.fetch_or (1u << (uint32_t) lane, std::memory_order_release);

    setLaneChain (lane, FxChainSnapshot {}, 0xffu);
    setLaneMix (lane, 0.0f, 0.0f);
}

float Engine::getLaneVolumeDb (int lane) const noexcept
{
    return juce::isPositiveAndBelow (lane, maxPlaylists)
               ? lanes[(size_t) lane].volumeDb.load (std::memory_order_relaxed)
               : 0.0f;
}

float Engine::getLanePan (int lane) const noexcept
{
    return juce::isPositiveAndBelow (lane, maxPlaylists)
               ? lanes[(size_t) lane].pan.load (std::memory_order_relaxed)
               : 0.0f;
}

bool Engine::isLaneChainSlotActive (int lane, int slot) const noexcept
{
    if (! juce::isPositiveAndBelow (lane, maxPlaylists) || ! juce::isPositiveAndBelow (slot, maxFxSlots))
        return false;

    const auto& runtime = lanes[(size_t) lane];
    const auto index = runtime.publishedChain.load (std::memory_order_acquire);
    const auto& chain = runtime.chains[(size_t) index];

    return slot < chain.count && chain.slots[(size_t) slot].type != EffectType::none;
}

void Engine::collectGarbage()
{
    const auto cutoff = juce::Time::getMillisecondCounter() - 2000u;
    retired.erase (std::remove_if (retired.begin(), retired.end(),
                                   [cutoff] (const auto& entry) { return entry.first < cutoff; }),
                   retired.end());
}

void Engine::setRepeatEnabled (bool shouldRepeat) noexcept { repeatEnabled.store (shouldRepeat); }
void Engine::setRateHz (float hz) noexcept { rateHz.store (std::max (0.5f, hz)); }
void Engine::setGainDb (float db) noexcept { gainDb.store (db); }

double Engine::currentIntervalSamples() const noexcept
{
    const auto hz = std::max (0.5f, rateHz.load());
    return std::max (1.0, sampleRate / (double) hz);
}

int Engine::getActiveVoiceCount() const noexcept
{
    int count = 0;
    for (const auto& v : voices)
        if (v.active)
            ++count;
    return count;
}

uint32_t Engine::getPlayhead (int lane) const noexcept
{
    return juce::isPositiveAndBelow (lane, maxPlaylists)
               ? lanes[(size_t) lane].nextIndex
               : 0u;
}

void Engine::noteOn (int note)
{
    HeldNote* target = nullptr;

    for (auto& n : heldNotes)
        if (n.active && n.note == note)
        {
            target = &n;
            break;
        }

    if (target == nullptr)
        for (auto& n : heldNotes)
            if (! n.active)
            {
                target = &n;
                break;
            }

    if (target == nullptr)
    {
        target = &heldNotes[(size_t) (heldCursor % maxHeldNotes)];
        heldCursor = (heldCursor + 1) % maxHeldNotes;
    }

    target->note = note;
    target->active = true;
    target->repeating = repeatEnabled.load();
    target->samplesToNextHit = currentIntervalSamples();

    triggerHit();
}

void Engine::noteOff (int note)
{
    for (auto& n : heldNotes)
        if (n.active && n.note == note)
        {
            n.active = false;
            n.repeating = false;
        }
}

void Engine::triggerHit()
{
    const auto published = orderPublishedIndex.load (std::memory_order_acquire);
    const auto& order = orderBuffers[(size_t) published];
    const auto count = juce::jlimit (0, maxPlaylists, order.count);

    for (int slotIndex = 0; slotIndex < count; ++slotIndex)
    {
        const auto lane = order.ids[(size_t) slotIndex];
        auto& runtime = lanes[(size_t) lane];
        auto snapshot = std::atomic_load_explicit (&runtime.snapshot, std::memory_order_acquire);

        if (snapshot == nullptr || snapshot->items.empty())
            continue;

        const auto index = (size_t) (runtime.nextIndex++ % (uint32_t) snapshot->items.size());
        startVoice (snapshot->items[index], lane);
    }
}

void Engine::startVoice (const PlaybackItem& item, int lane)
{
    if (item.sample == nullptr)
        return;

    const auto& sample = *item.sample;
    const auto length = sample.buffer.getNumSamples();

    if (length <= 0 || sample.sourceSampleRate <= 0.0)
        return;

    const auto startFrame = juce::jlimit (0, length - 1,
                                          (int) std::floor (item.trimStart * (double) length));
    const auto endFrame = juce::jlimit (startFrame + 1, length,
                                        (int) std::ceil (item.trimEnd * (double) length));

    auto& voice = voices[(size_t) (voiceCursor % maxVoices)];
    voiceCursor = (voiceCursor + 1) % maxVoices;

    // Copy the settings by value. Later edits replace the store's PlaybackItem
    // but cannot alter this voice, and the voice retains no snapshot pointer.
    voice.item = item;
    voice.lane = juce::jlimit (0, maxPlaylists - 1, lane);
    voice.startFrame = startFrame;
    voice.endFrame = endFrame;
    voice.position = item.reverse ? (double) (endFrame - 1) : (double) startFrame;
    voice.increment = (sample.sourceSampleRate / sampleRate) * (double) item.pitchRatio;
    voice.active = true;
}

void Engine::advanceHeldNotes()
{
    if (! repeatEnabled.load())
    {
        for (auto& n : heldNotes)
            n.repeating = false;
        return;
    }

    const auto interval = currentIntervalSamples();

    for (auto& n : heldNotes)
    {
        if (! n.active || ! n.repeating)
            continue;

        n.samplesToNextHit -= 1.0;

        if (n.samplesToNextHit <= 0.0)
        {
            triggerHit();
            n.samplesToNextHit += interval;
            if (n.samplesToNextHit <= 0.0)
                n.samplesToNextHit = interval;
        }
    }
}

void Engine::handleMessage (const juce::MidiMessage& message, int)
{
    if (message.isNoteOn())
        noteOn (message.getNoteNumber());
    else if (message.isNoteOff())
        noteOff (message.getNoteNumber());
    else if (message.isAllNotesOff())
        for (auto& n : heldNotes)
        {
            n.active = false;
            n.repeating = false;
        }
    else if (message.isAllSoundOff())
    {
        for (auto& n : heldNotes)
        {
            n.active = false;
            n.repeating = false;
        }
        for (auto& v : voices)
            v.active = false;
    }
}

void Engine::applyLaneResetRequests() noexcept
{
    const auto mask = killLaneMask.exchange (0, std::memory_order_acquire);

    if (mask == 0)
        return;

    for (int lane = 0; lane < maxPlaylists; ++lane)
    {
        if ((mask & (1u << (uint32_t) lane)) == 0)
            continue;

        for (auto& voice : voices)
            if (voice.active && voice.lane == lane)
                voice.active = false;

        for (auto& state : lanes[(size_t) lane].fxStates)
            resetEffect (state);

        laneBuffers[(size_t) lane].clear();
    }
}

void Engine::processChunk (juce::AudioBuffer<float>& buffer, int startSample, int numSamples,
                           const juce::MidiBuffer&, juce::MidiBufferIterator& event,
                           juce::MidiBufferIterator& eventEnd)
{
    const auto orderIndex = orderPublishedIndex.load (std::memory_order_acquire);
    orderInUseIndex.store (orderIndex, std::memory_order_release);
    const auto& order = orderBuffers[(size_t) orderIndex];

    const auto laneCount = juce::jlimit (0, maxPlaylists, order.count);
    int laneIds[maxPlaylists];
    const FxChainSnapshot* chains[maxPlaylists];
    EffectState* states[maxPlaylists];

    applyLaneResetRequests();

    for (int i = 0; i < laneCount; ++i)
    {
        const auto lane = order.ids[(size_t) i];
        laneIds[i] = lane;

        auto& runtime = lanes[(size_t) lane];
        const auto chainIndex = runtime.publishedChain.load (std::memory_order_acquire);
        runtime.inUseChain.store (chainIndex, std::memory_order_release);
        chains[i] = &runtime.chains[(size_t) chainIndex];
        states[i] = runtime.fxStates.data();

        const auto resetMask = runtime.resetMask.exchange (0, std::memory_order_acquire);

        for (int bit = 0; bit < maxFxSlots; ++bit)
            if ((resetMask & (1u << (uint32_t) bit)) != 0)
                resetEffect (runtime.fxStates[(size_t) bit]);

        const auto volume = juce::Decibels::decibelsToGain (
            juce::jlimit (-60.0f, 12.0f, runtime.volumeDb.load()));
        float left = 1.0f, right = 1.0f;
        panGains (runtime.pan.load(), left, right);
        runtime.gainL.setTargetValue (volume * left);
        runtime.gainR.setTargetValue (volume * right);

        laneBuffers[(size_t) lane].clear (0, numSamples);
    }

    const int numChannels = buffer.getNumChannels();

    for (int i = 0; i < numSamples; ++i)
    {
        // Timers advance before MIDI is handled so a note-on's first
        // interval starts counting on the following sample.
        advanceHeldNotes();

        if (startSample == 0 && i == 0)
        {
            const auto preview = previewRequested.load();
            if (preview != previewActive)
            {
                previewActive = preview;
                if (preview) noteOn (-2);
                else noteOff (-2);
            }
        }

        const auto absolutePosition = startSample + i;

        while (event != eventEnd && (*event).samplePosition <= absolutePosition)
        {
            handleMessage ((*event).getMessage(), absolutePosition);
            ++event;
        }

        for (auto& voice : voices)
        {
            if (! voice.active)
                continue;

            const auto lane = juce::jlimit (0, maxPlaylists - 1, voice.lane);
            auto& laneBuffer = laneBuffers[(size_t) lane];
            auto* mixLeft = laneBuffer.getWritePointer (0);
            auto* mixRight = laneBuffer.getWritePointer (1);

            const auto& sample = *voice.item.sample;
            const auto length = sample.buffer.getNumSamples();
            const auto position = (int) voice.position;

            const bool outOfRange = voice.item.reverse ? (position < voice.startFrame)
                                                       : (position >= voice.endFrame);

            if (outOfRange || position < 0 || position >= length)
            {
                voice.active = false;
                continue;
            }

            const auto* channel0 = sample.buffer.getReadPointer (0);
            const auto* channel1 = sample.isStereo() ? sample.buffer.getReadPointer (1) : nullptr;

            // Interpolate within the trimmed range only, so a trim never leaks
            // audio from outside the handle positions.
            const auto nextPosition = juce::jlimit (voice.startFrame, voice.endFrame - 1,
                                                    voice.item.reverse ? position - 1 : position + 1);
            const auto fraction = (float) (voice.position - (double) position);

            auto readChannel = [position, nextPosition, fraction] (const float* data)
            {
                const auto current = data[position];
                const auto next = data[nextPosition];
                return current + (next - current) * fraction;
            };

            auto sampleLeft = readChannel (channel0);
            auto sampleRight = channel1 != nullptr ? readChannel (channel1) : sampleLeft;

            // v1 entries were decoded from channel 0 only. Keep that exact
            // behaviour until the user explicitly opts into stereo via L/R.
            if (voice.item.legacyMono)
                sampleRight = sampleLeft;

            if (voice.item.invert)
            {
                sampleLeft = -sampleLeft;
                sampleRight = -sampleRight;
            }

            if (voice.item.swapChannels)
                std::swap (sampleLeft, sampleRight);

            mixLeft[i] += sampleLeft * voice.item.gainLinear * voice.item.panLeft;
            mixRight[i] += sampleRight * voice.item.gainLinear * voice.item.panRight;

            voice.position += voice.item.reverse ? -voice.increment : voice.increment;

            const auto pastEnd = voice.item.reverse ? (voice.position < (double) voice.startFrame)
                                                    : (voice.position >= (double) voice.endFrame);
            if (pastEnd)
                voice.active = false;
        }
    }

    auto* outLeft = buffer.getWritePointer (0, startSample);
    auto* outRight = numChannels > 1 ? buffer.getWritePointer (1, startSample) : nullptr;

    for (int laneIndex = 0; laneIndex < laneCount; ++laneIndex)
    {
        const auto lane = laneIds[laneIndex];
        auto& runtime = lanes[(size_t) lane];
        auto& laneBuffer = laneBuffers[(size_t) lane];
        auto* laneLeft = laneBuffer.getWritePointer (0);
        auto* laneRight = laneBuffer.getWritePointer (1);
        auto& chain = *chains[laneIndex];
        auto* laneStates = states[laneIndex];

        // Sanitise before the chain: a non-finite value must never reach a
        // filter and poison its state for later blocks.
        for (int i = 0; i < numSamples; ++i)
        {
            laneLeft[i] = std::isfinite (laneLeft[i]) ? laneLeft[i] : 0.0f;
            laneRight[i] = std::isfinite (laneRight[i]) ? laneRight[i] : 0.0f;
        }

        const auto chainCount = juce::jlimit (0, maxFxSlots, chain.count);

        for (int slotIndex = 0; slotIndex < chainCount; ++slotIndex)
        {
            const auto& slot = chain.slots[(size_t) slotIndex];

            if (slot.type == EffectType::none || slot.bypassed)
                continue;

            const auto stateIndex = juce::jlimit (0, maxFxSlots - 1, slot.stateIndex);
            processEffect (laneStates[stateIndex], slot.type, slot.params, laneBuffer, numSamples);
        }

        for (int i = 0; i < numSamples; ++i)
        {
            auto left = laneLeft[i];
            auto right = laneRight[i];

            left = std::isfinite (left) ? juce::jlimit (-8.0f, 8.0f, left) : 0.0f;
            right = std::isfinite (right) ? juce::jlimit (-8.0f, 8.0f, right) : 0.0f;

            outLeft[i] += left * runtime.gainL.getNextValue();
            if (outRight != nullptr)
                outRight[i] += right * runtime.gainR.getNextValue();
            else
                runtime.gainR.getNextValue();
        }
    }

    for (int i = 0; i < numSamples; ++i)
    {
        const auto gain = gainSmoother.getNextValue();
        outLeft[i] *= gain;

        if (outRight != nullptr)
            outRight[i] *= gain;
    }
}

void Engine::process (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi)
{
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    if (numSamples <= 0 || numChannels <= 0)
        return;

    buffer.clear();

    gainSmoother.setTargetValue (juce::Decibels::decibelsToGain (gainDb.load()));

    auto event = midi.begin();
    auto eventEnd = midi.end();

    const auto chunkSize = juce::jmax (32, maxBlockSize);
    int position = 0;

    while (position < numSamples)
    {
        const auto count = juce::jmin (chunkSize, numSamples - position);
        processChunk (buffer, position, count, midi, event, eventEnd);
        position += count;
    }

    // Keep any extra output channels silent.
    for (int ch = 2; ch < numChannels; ++ch)
        buffer.clear (ch, 0, numSamples);
}

} // namespace shooter
