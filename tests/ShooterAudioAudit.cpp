// Focused native regressions for the 0..3000 ms lane offset and for the five
// insert effects. Compiled by the normal tests target; also runnable through
// tests/AuditRunner.cpp without the editor/processor modules.
#include "ShooterAudioAudit.h"

#include "Dsp.h"
#include "Engine.h"
#include "PlaylistStore.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

using namespace shooter;

namespace shooter_audit
{
namespace
{
constexpr double pi = 3.14159265358979323846;
CheckFn checker = nullptr;
int failures = 0;

void check (bool condition, const char* expression, int line)
{
    if (checker != nullptr)
        checker (condition, expression, line);
    else if (! condition)
    {
        ++failures;
        std::printf ("FAIL line %d: %s\n", line, expression);
    }
}

#define CHECK(cond) check ((cond), #cond, __LINE__)

struct Rendered
{
    std::vector<float> left, right;
};

struct MidiAt
{
    int frame = 0;
    juce::MidiMessage message;
};

std::shared_ptr<Sample> makeConstantSample (float value, int frames, double rate)
{
    auto sample = std::make_shared<Sample>();
    sample->buffer.setSize (1, frames);
    for (int i = 0; i < frames; ++i)
        sample->buffer.setSample (0, i, value);
    sample->sourceSampleRate = rate;
    sample->name = "constant";
    return sample;
}

PlaybackItem itemFor (const std::shared_ptr<Sample>& sample)
{
    PlaybackItem item;
    item.sample = sample.get();
    return item;
}

std::shared_ptr<const Snapshot> snapshotOf (const std::vector<PlaybackItem>& items)
{
    auto snapshot = std::make_shared<Snapshot>();
    snapshot->items = items;
    return snapshot;
}

Rendered render (Engine& engine, int frames, int block,
                 const std::vector<MidiAt>& events = {})
{
    Rendered out;
    out.left.assign ((size_t) frames, 0.0f);
    out.right.assign ((size_t) frames, 0.0f);
    juce::AudioBuffer<float> buffer (2, juce::jmax (1, block));

    for (int start = 0; start < frames; start += block)
    {
        const int count = juce::jmin (block, frames - start);
        buffer.setSize (2, count, false, false, true);
        buffer.clear();

        juce::MidiBuffer midi;
        for (const auto& event : events)
            if (event.frame >= start && event.frame < start + count)
                midi.addEvent (event.message, event.frame - start);

        engine.process (buffer, midi);

        for (int i = 0; i < count; ++i)
        {
            out.left[(size_t) (start + i)] = buffer.getSample (0, i);
            out.right[(size_t) (start + i)] = buffer.getSample (1, i);
        }
    }

    return out;
}

float firstNonZero (const std::vector<float>& x, float threshold = 1.0e-7f)
{
    for (int i = 0; i < (int) x.size(); ++i)
        if (std::abs (x[(size_t) i]) > threshold)
            return (float) i;
    return -1.0f;
}

juce::File makeWav (const juce::File& dir, const juce::String& name, int frames,
                   float amplitude, double rate = 48000.0)
{
    juce::WavAudioFormat wav;
    auto file = dir.getChildFile (name);
    file.deleteFile();

    std::unique_ptr<juce::FileOutputStream> stream (file.createOutputStream());
    if (stream == nullptr) return {};

    std::unique_ptr<juce::AudioFormatWriter> writer (
        wav.createWriterFor (stream.get(), rate, 1, 24, {}, 0));
    if (writer == nullptr) return {};
    stream.release();

    juce::AudioBuffer<float> buffer (1, frames);
    for (int i = 0; i < frames; ++i)
        buffer.setSample (0, i, amplitude);

    writer->writeFromAudioSampleBuffer (buffer, 0, frames);
    writer->flush();
    return file;
}

void testZeroOffsetUnchanged()
{
    auto sample = makeConstantSample (0.25f, 600, 48000.0);
    auto setup = [&] (Engine& engine, bool setZero)
    {
        engine.prepare (48000.0, 512);
        engine.setRepeatEnabled (false);
        engine.setRateHz (1.0f);
        engine.setPlaylist (0, snapshotOf ({ itemFor (sample) }));
        if (setZero) engine.setLaneOffsetMs (0, 0.0);
    };

    Engine explicitZero, legacy;
    setup (explicitZero, true);
    setup (legacy, false);

    const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) },
                                       { 100, juce::MidiMessage::noteOff (1, 60) } };
    auto a = render (explicitZero, 600, 64, events);
    auto b = render (legacy, 600, 64, events);

    bool identical = true;
    for (size_t i = 0; i < a.left.size(); ++i)
        identical = identical && a.left[i] == b.left[i] && a.right[i] == b.right[i];

    CHECK (identical);
    CHECK (a.left[0] == 0.25f);
}

void testSingleLaneDelayAndOffsets()
{
    auto s0 = makeConstantSample (0.1f, 200000, 48000.0);
    auto s1 = makeConstantSample (0.2f, 200000, 48000.0);
    auto s2 = makeConstantSample (0.4f, 200000, 48000.0);

    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRepeatEnabled (false);
    engine.setRateHz (1.0f);
    engine.setPlaylist (0, snapshotOf ({ itemFor (s0) }));
    engine.setPlaylist (1, snapshotOf ({ itemFor (s1) }));
    engine.setPlaylist (2, snapshotOf ({ itemFor (s2) }));
    engine.setLaneOffsetMs (0, 0.0);
    engine.setLaneOffsetMs (1, 5.0);    // 240 samples
    engine.setLaneOffsetMs (2, 3000.0); // 144000 samples

    const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
    auto out = render (engine, 150000, 512, events);

    CHECK (out.left[0] == 0.1f);      // lane 0 immediately
    CHECK (std::abs (out.left[239] - 0.1f) < 1.0e-6f); // lane 1 not yet
    CHECK (std::abs (out.left[240] - 0.3f) < 1.0e-6f); // lane 1 joins
    CHECK (std::abs (out.left[143999] - 0.3f) < 1.0e-6f);
    CHECK (std::abs (out.left[144000] - 0.7f) < 1.0e-6f); // lane 2 joins at exactly 3 s

    CHECK (firstNonZero (out.left) == 0.0f);
    CHECK (engine.getLaneOffsetMs (0) == 0.0);
    CHECK (std::abs (engine.getLaneOffsetMs (1) - 5.0) < 1.0e-6);
    CHECK (std::abs (engine.getLaneOffsetMs (2) - 3000.0) < 1.0e-6);

    engine.setLaneOffsetMs (0, 9000.0);
    CHECK (engine.getLaneOffsetMs (0) == 3000.0);
    engine.setLaneOffsetMs (0, std::numeric_limits<double>::quiet_NaN());
    CHECK (engine.getLaneOffsetMs (0) == 0.0);
    engine.setLaneOffsetMs (-1, 100.0);
    engine.setLaneOffsetMs (maxPlaylists, 100.0);
    CHECK (engine.getLaneOffsetMs (-1) == 0.0);
    CHECK (engine.getLaneOffsetMs (maxPlaylists) == 0.0);

    // Lane order is independent of delay: the offset belongs to the lane id,
    // not to its position in the trigger order.
    Engine reordered;
    reordered.prepare (48000.0, 512);
    reordered.setRepeatEnabled (false);
    reordered.setRateHz (1.0f);
    reordered.setPlaylist (0, snapshotOf ({ itemFor (s0) }));
    reordered.setPlaylist (1, snapshotOf ({ itemFor (s1) }));
    reordered.setLaneOffsetMs (0, 10.0);
    reordered.setLaneOffsetMs (1, 20.0);
    int order[] = { 1, 0 };
    reordered.setLaneOrder (order, 2);
    auto swapped = render (reordered, 1200, 128, events);
    CHECK (swapped.left[479] == 0.0f);
    CHECK (std::abs (swapped.left[480] - 0.1f) < 1.0e-6f);
    CHECK (std::abs (swapped.left[960] - 0.3f) < 1.0e-6f);
}

void testSampleRatesAndBlockSizes()
{
    const struct { double rate; int expected1ms; } cases[] = {
        { 44100.0, 44 }, { 48000.0, 48 }, { 96000.0, 96 }
    };

    for (const auto& c : cases)
    {
        auto sample = makeConstantSample (0.3f, 40000, c.rate);
        Engine engine;
        engine.prepare (c.rate, 512);
        engine.setRepeatEnabled (false);
        engine.setRateHz (1.0f);
        engine.setPlaylist (0, snapshotOf ({ itemFor (sample) }));
        engine.setLaneOffsetMs (0, 1.0);

        const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
        auto out = render (engine, 512, 64, events);
        CHECK (firstNonZero (out.left) == (float) c.expected1ms);
    }

    // 3 s at every supported rate, well beyond one host block.
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        auto sample = makeConstantSample (0.3f, (int) (rate * 3.2), rate);
        Engine engine;
        engine.prepare (rate, 512);
        engine.setRepeatEnabled (false);
        engine.setRateHz (1.0f);
        engine.setPlaylist (0, snapshotOf ({ itemFor (sample) }));
        engine.setLaneOffsetMs (0, 3000.0);

        const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
        const int expected = (int) std::llround (rate * 3.0);
        auto out = render (engine, expected + 600, 512, events);
        CHECK (firstNonZero (out.left) == (float) expected);
    }

    // Host chunk size must not move the onset, and offsets > one block must
    // survive the partition.
    auto sample = makeConstantSample (0.3f, 40000, 48000.0);
    std::vector<float> reference;
    for (int block : { 32, 64, 257, 512, 1024 })
    {
        Engine engine;
        engine.prepare (48000.0, 512);
        engine.setRepeatEnabled (false);
        engine.setRateHz (1.0f);
        engine.setPlaylist (0, snapshotOf ({ itemFor (sample) }));
        engine.setLaneOffsetMs (0, 10.0);

        const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
        auto out = render (engine, 2000, block, events);
        CHECK (firstNonZero (out.left) == 480.0f);

        if (reference.empty())
            reference = out.left;
        else
        {
            bool identical = true;
            for (size_t i = 0; i < reference.size(); ++i)
                identical = identical && reference[i] == out.left[i];
            CHECK (identical);
        }
    }
}

void testRepeatAndHeldRelease()
{
    auto sample = makeConstantSample (0.4f, 50, 48000.0);
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRepeatEnabled (true);
    engine.setRateHz (100.0f); // 480-sample interval
    engine.setPlaylist (0, snapshotOf ({ itemFor (sample) }));
    engine.setLaneOffsetMs (0, 10.0); // 480 samples

    const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
    auto held = render (engine, 2400, 64, events);

    CHECK (held.left[479] == 0.0f);
    CHECK (held.left[480] == 0.4f);
    CHECK (held.left[529] == 0.4f);
    CHECK (held.left[530] == 0.0f);
    CHECK (held.left[959] == 0.0f);
    CHECK (held.left[960] == 0.4f);
    CHECK (held.left[1440] == 0.4f);

    // Release stops future scheduling but the already-triggered delayed hit
    // still sounds (same lifetime as any triggered voice).
    Engine tail;
    tail.prepare (48000.0, 512);
    tail.setRepeatEnabled (true);
    tail.setRateHz (100.0f);
    tail.setPlaylist (0, snapshotOf ({ itemFor (sample) }));
    tail.setLaneOffsetMs (0, 10.0);

    const std::vector<MidiAt> release { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) },
                                       { 100, juce::MidiMessage::noteOff (1, 60) } };
    auto released = render (tail, 1200, 64, release);
    CHECK (released.left[480] == 0.4f);
    CHECK (released.left[960] == 0.0f);
    CHECK (tail.getActiveVoiceCount() == 0);

    // The web editor's UI gate is the same engine path (`setPreviewHeld`), so
    // it must honour the lane offset too.
    Engine preview;
    preview.prepare (48000.0, 512);
    preview.setRepeatEnabled (true);
    preview.setRateHz (100.0f);
    preview.setPlaylist (0, snapshotOf ({ itemFor (sample) }));
    preview.setLaneOffsetMs (0, 10.0);
    preview.setPreviewHeld (true);
    auto heldPreview = render (preview, 400, 64, {});
    CHECK (firstNonZero (heldPreview.left) < 0.0f); // delayed hit not due yet
    preview.setPreviewHeld (false);
    auto releasedPreview = render (preview, 1200, 64, {});
    CHECK (releasedPreview.left[80] == 0.4f);   // hit already triggered at t=0
    CHECK (releasedPreview.left[129] == 0.4f);
    CHECK (releasedPreview.left[130] == 0.0f);
    CHECK (releasedPreview.left[560] == 0.0f);  // no repeat at t=960 after release
}

void testRunningVoiceIsNotMoved()
{
    auto sample = makeConstantSample (0.2f, 20000, 48000.0);
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRepeatEnabled (false);
    engine.setRateHz (1.0f);
    engine.setPlaylist (0, snapshotOf ({ itemFor (sample) }));

    const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
    auto first = render (engine, 200, 64, events);
    CHECK (first.left[0] == 0.2f);

    engine.setLaneOffsetMs (0, 3000.0);
    auto second = render (engine, 200, 64, {});
    bool continuous = true;
    for (float v : second.left) continuous = continuous && v == 0.2f;
    CHECK (continuous); // a running voice is never moved by a later offset edit
}

void testPendingCapturesSnapshotAtTrigger()
{
    auto a = makeConstantSample (0.1f, 2000, 48000.0);
    auto b = makeConstantSample (0.2f, 2000, 48000.0);

    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRepeatEnabled (false);
    engine.setRateHz (1.0f);
    engine.setPlaylist (0, snapshotOf ({ itemFor (a) }));
    engine.setLaneOffsetMs (0, 10.0);

    const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
    auto first = render (engine, 64, 64, events);
    CHECK (firstNonZero (first.left) < 0.0f);

    // The pending hit keeps the PlaybackItem copied at trigger time, even
    // though the lane snapshot is replaced before its deadline.
    engine.setPlaylist (0, snapshotOf ({ itemFor (b) }));
    auto afterSwap = render (engine, 1000, 64, {});
    CHECK (firstNonZero (afterSwap.left) == 416.0f);
    CHECK (afterSwap.left[416] == 0.1f);
    CHECK (afterSwap.left[415] == 0.0f);
}

void testOffsetEditAtTriggerAndRoundRobin()
{
    auto a = makeConstantSample (0.1f, 200000, 48000.0);
    auto b = makeConstantSample (0.2f, 200000, 48000.0);

    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRepeatEnabled (false);
    engine.setRateHz (1.0f);
    engine.setPlaylist (0, snapshotOf ({ itemFor (a), itemFor (b) }));
    engine.setLaneOffsetMs (0, 10.0);

    const std::vector<MidiAt> first { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
    auto one = render (engine, 600, 64, first);
    CHECK (one.left[479] == 0.0f);
    CHECK (one.left[480] == 0.1f);
    CHECK (engine.getPlayhead (0) == 1u);

    // Change the captured setting while the first voice is still waiting.
    engine.setLaneOffsetMs (0, 20.0);
    auto waiting = render (engine, 200, 64, {});
    CHECK (waiting.left[0] == 0.1f); // first voice was not moved

    const std::vector<MidiAt> second { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
    auto two = render (engine, 1200, 64, second);
    CHECK (std::abs (two.left[959] - 0.1f) < 1.0e-6f); // first voice still sounding
    CHECK (std::abs (two.left[960] - 0.3f) < 1.0e-6f); // 0.1 + 0.2 at 20 ms
    CHECK (engine.getPlayhead (0) == 2u); // round-robin preserved
}

void testRemovalAndResetKillPending()
{
    auto sample = makeConstantSample (0.5f, 200000, 48000.0);

    Engine removed;
    removed.prepare (48000.0, 512);
    removed.setRepeatEnabled (false);
    removed.setPlaylist (0, snapshotOf ({ itemFor (sample) }));
    removed.setLaneOffsetMs (0, 3000.0);

    const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
    auto started = render (removed, 64, 64, events);
    CHECK (firstNonZero (started.left) < 0.0f); // pending, no sound yet

    removed.releaseLane (0);
    auto after = render (removed, 200000, 512, {});
    CHECK (firstNonZero (after.left) < 0.0f);
    CHECK (removed.getActiveVoiceCount() == 0);
    CHECK (removed.getLaneOffsetMs (0) == 0.0);

    Engine reset;
    reset.prepare (48000.0, 512);
    reset.setRepeatEnabled (false);
    reset.setPlaylist (0, snapshotOf ({ itemFor (sample) }));
    reset.setLaneOffsetMs (0, 3000.0);
    auto pending = render (reset, 64, 64, events);
    CHECK (firstNonZero (pending.left) < 0.0f);
    reset.reset();
    auto cleared = render (reset, 200000, 512, {});
    CHECK (firstNonZero (cleared.left) < 0.0f);
    CHECK (reset.getActiveVoiceCount() == 0);
}

void testStoreOffsetAndPersistence (const juce::File& dir)
{
    auto file = makeWav (dir, "offset_store.wav", 4800, 0.25f);
    CHECK (file.existsAsFile());

    Engine engine;
    PlaylistStore store (engine);
    CHECK (store.addFiles (0, juce::StringArray { file.getFullPathName() }) == 1);

    CHECK (store.getPlaylistOffsetMs (0) == 0.0);
    CHECK (store.getPlaylistOffsetMs (99) == 0.0);
    CHECK (! store.setPlaylistOffsetMs (99, 100.0));
    CHECK (! store.setPlaylistOffsetMs (0, std::numeric_limits<double>::quiet_NaN()));
    CHECK (! store.setPlaylistOffsetMs (0, std::numeric_limits<double>::infinity()));
    CHECK (store.getPlaylistOffsetMs (0) == 0.0);

    CHECK (store.setPlaylistOffsetMs (0, 5000.0));
    CHECK (store.getPlaylistOffsetMs (0) == 3000.0);
    CHECK (engine.getLaneOffsetMs (store.getLaneId (0)) == 3000.0);
    CHECK (store.setPlaylistOffsetMs (0, -12.0));
    CHECK (store.getPlaylistOffsetMs (0) == 0.0);
    CHECK (store.setPlaylistOffsetMs (0, 1234.5));
    CHECK (! store.setPlaylistOffsetMs (0, 1234.5)); // unchanged

    const auto state = store.createState();
    CHECK (state.hasType ("PLAYLISTS"));
    CHECK ((int) state.getProperty ("version") == 3);
    const auto list = state.getChildWithName ("PLAYLIST");
    CHECK (list.isValid());
    CHECK (std::abs ((double) list.getProperty ("offsetMs", -1.0) - 1234.5) < 1.0e-9);

    store.setPlaylistOffsetMs (0, 0.0);
    CHECK (store.restoreState (state));
    CHECK (std::abs (store.getPlaylistOffsetMs (0) - 1234.5) < 1.0e-9);
    CHECK (std::abs (engine.getLaneOffsetMs (store.getLaneId (0)) - 1234.5) < 1.0e-9);

    // Legacy v3 state without the optional property defaults to 0.
    auto legacy = state.createCopy();
    for (int i = 0; i < legacy.getNumChildren(); ++i)
        legacy.getChild (i).removeProperty ("offsetMs", nullptr);
    CHECK (store.restoreState (legacy));
    CHECK (store.getPlaylistOffsetMs (0) == 0.0);
    CHECK (engine.getLaneOffsetMs (store.getLaneId (0)) == 0.0);

    // Corrupt or out-of-range stored values are sanitized on restore.
    auto corrupt = state.createCopy();
    corrupt.getChild (0).setProperty ("offsetMs", std::numeric_limits<double>::infinity(), nullptr);
    CHECK (store.restoreState (corrupt));
    CHECK (store.getPlaylistOffsetMs (0) == 0.0);
    corrupt.getChild (0).setProperty ("offsetMs", 99999.0, nullptr);
    CHECK (store.restoreState (corrupt));
    CHECK (store.getPlaylistOffsetMs (0) == 3000.0);
    corrupt.getChild (0).setProperty ("offsetMs", -50.0, nullptr);
    CHECK (store.restoreState (corrupt));
    CHECK (store.getPlaylistOffsetMs (0) == 0.0);

    // An older v2 tree also defaults to 0.
    juce::ValueTree v2 ("PLAYLISTS");
    v2.setProperty ("version", 2, nullptr);
    for (int i = 0; i < numDefaultPlaylists; ++i)
    {
        juce::ValueTree playlist ("PLAYLIST");
        playlist.setProperty ("name", defaultPlaylistNames[i], nullptr);
        v2.addChild (playlist, -1, nullptr);
    }
    CHECK (store.restoreState (v2));
    for (int i = 0; i < store.getNumPlaylists(); ++i)
        CHECK (store.getPlaylistOffsetMs (i) == 0.0);

    // A removed custom lane cannot leak its offset into a re-used lane id.
    CHECK (store.addCustomPlaylist ("Delay") == 4);
    const auto lane = store.getLaneId (4);
    CHECK (store.setPlaylistOffsetMs (4, 777.0));
    CHECK (store.addFiles (4, juce::StringArray { file.getFullPathName() }) == 1);
    CHECK (store.removePlaylist (4));
    CHECK (engine.getLaneOffsetMs (lane) == 0.0);
    CHECK (store.addCustomPlaylist ("Delay2") == 4);
    CHECK (store.getLaneId (4) == lane);
    CHECK (store.getPlaylistOffsetMs (4) == 0.0);
    CHECK (engine.getLaneOffsetMs (lane) == 0.0);
}

void testStoreOffsetDrivesAudioAndRemoval (const juce::File& dir)
{
    auto file = makeWav (dir, "offset_audio.wav", 4800, 0.3f);
    Engine engine;
    PlaylistStore store (engine);
    CHECK (store.addCustomPlaylist ("Late") == 4);
    CHECK (store.addFiles (4, juce::StringArray { file.getFullPathName() }) == 1);
    CHECK (store.setPlaylistOffsetMs (4, 10.0));

    engine.prepare (48000.0, 512);
    engine.setRepeatEnabled (false);
    engine.setRateHz (1.0f);

    const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
    auto out = render (engine, 600, 64, events);
    CHECK (firstNonZero (out.left) == 480.0f);

    // Pending delayed voice is killed by playlist removal.
    CHECK (store.removePlaylist (4));
    auto after = render (engine, 200000, 512, {});
    CHECK (firstNonZero (after.left) < 0.0f);
}


bool hasPulseAt (const Rendered& audio, int index, float minimum, int length = 10)
{
    if (index < 0 || index + length > (int) audio.left.size())
        return false;

    for (int i = 0; i < length; ++i)
        if (audio.left[(size_t) (index + i)] < minimum)
            return false;

    return index + length == (int) audio.left.size()
               || audio.left[(size_t) (index + length)] == 0.0f;
}

void testStoreOffsetBeyondHundredMs (const juce::File& dir)
{
    auto file = makeWav (dir, "offset_long.wav", 4800, 0.3f);
    CHECK (file.existsAsFile());

    Engine engine;
    PlaylistStore store (engine);
    CHECK (store.addFiles (0, juce::StringArray { file.getFullPathName() }) == 1);

    engine.prepare (48000.0, 512);
    engine.setRepeatEnabled (false);
    engine.setRateHz (1.0f);

    const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };

    // 1500 ms must delay the first sample past the old 100 ms preview limit.
    CHECK (store.setPlaylistOffsetMs (0, 1500.0));
    auto longDelay = render (engine, 80000, 512, events);
    CHECK (firstNonZero (longDelay.left) == 72000.0f);
    CHECK (std::abs (longDelay.left[72000]) > 0.2f);
    CHECK (std::abs (longDelay.left[72000 + 100]) > 0.2f);

    // The full 3000 ms endpoint stays sample-accurate and is not clamped early.
    CHECK (store.setPlaylistOffsetMs (0, 3000.0));
    auto maxDelay = render (engine, 160000, 512, events);
    CHECK (firstNonZero (maxDelay.left) == 144000.0f);
    CHECK (std::abs (maxDelay.left[144000]) > 0.2f);
    CHECK (std::abs (maxDelay.left[144000 + 100]) > 0.2f);
}

void testPendingHitsSurviveSupportedSettings()
{
    // 4 lanes, 30 Hz held repeat, every lane delayed by the full 3 s. With
    // voices allocated at trigger time this needs more than 128 slots and all
    // pending hits are stolen before they sound; the pending queue must keep
    // them.
    auto makeFourLanes = [&] (Engine& engine, float value, bool sixteen,
                              std::vector<std::shared_ptr<Sample>>& keep)
    {
        engine.prepare (48000.0, 512);
        engine.setRepeatEnabled (true);
        engine.setRateHz (30.0f);
        engine.setNumActivePlaylists (sixteen ? 16 : 4);

        for (int lane = 0; lane < (sixteen ? 16 : 4); ++lane)
        {
            auto sample = makeConstantSample (value, 10, 48000.0);
            keep.push_back (sample);
            engine.setPlaylist (lane, snapshotOf ({ itemFor (sample) }));
            engine.setLaneOffsetMs (lane, 3000.0);
        }
    };

    {
        Engine engine;
        std::vector<std::shared_ptr<Sample>> keep;
        makeFourLanes (engine, 0.1f, false, keep);
        const std::vector<MidiAt> held { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
        auto out = render (engine, (int) (4.2 * 48000.0), 512, held);

        CHECK (firstNonZero (out.left) == 144000.0f);
        CHECK (hasPulseAt (out, 144000, 0.39f));
        CHECK (hasPulseAt (out, 145600, 0.39f));
        CHECK (hasPulseAt (out, 147200, 0.39f));
        CHECK (hasPulseAt (out, 192000, 0.39f));
    }

    {
        Engine engine;
        std::vector<std::shared_ptr<Sample>> keep;
        makeFourLanes (engine, 0.05f, true, keep);
        const std::vector<MidiAt> held { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };
        auto out = render (engine, (int) (4.1 * 48000.0), 512, held);

        CHECK (firstNonZero (out.left) == 144000.0f);
        CHECK (hasPulseAt (out, 144000, 0.79f));
        CHECK (hasPulseAt (out, 145600, 0.79f));
        CHECK (hasPulseAt (out, 192000, 0.79f));
    }

    {
        Engine engine;
        std::vector<std::shared_ptr<Sample>> keep;
        makeFourLanes (engine, 0.1f, false, keep);
        const std::vector<MidiAt> held {
            { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) },
            { 0, juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100) },
            { 0, juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100) }
        };
        auto out = render (engine, (int) (4.1 * 48000.0), 512, held);

        CHECK (firstNonZero (out.left) == 144000.0f);
        CHECK (hasPulseAt (out, 144000, 1.19f));
        CHECK (hasPulseAt (out, 145600, 1.19f));
        CHECK (hasPulseAt (out, 192000, 1.19f));
    }

    {
        Engine engine;
        std::vector<std::shared_ptr<Sample>> keep;
        makeFourLanes (engine, 0.1f, false, keep);
        engine.setPreviewHeld (true);
        auto out = render (engine, (int) (4.1 * 48000.0), 512, {});

        CHECK (firstNonZero (out.left) >= 143999.0f);
        CHECK (hasPulseAt (out, 144000, 0.39f));
        CHECK (hasPulseAt (out, 145600, 0.39f));
    }

    // Worst supported case: 16 lanes, 16 simultaneous held notes at 30 Hz,
    // 3 s offset. 16 * 16 * 90 = 23040 pending hits, below the 23552 bound.
    {
        Engine engine;
        std::vector<std::shared_ptr<Sample>> keep;
        makeFourLanes (engine, 0.02f, true, keep);

        std::vector<MidiAt> sixteenNotes;
        for (int note = 60; note < 76; ++note)
            sixteenNotes.push_back ({ 0, juce::MidiMessage::noteOn (1, note, (juce::uint8) 100) });

        auto out = render (engine, (int) (4.1 * 48000.0), 512, sixteenNotes);

        CHECK (firstNonZero (out.left) == 144000.0f);
        CHECK (hasPulseAt (out, 144000, 0.1f, 10));
        CHECK (engine.getDroppedPendingHits() == 0u);
    }
}
} // namespace

int runOffsetTests (CheckFn fn)
{
    checker = fn;
    failures = 0;

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("Shooter-audit-offset-" + juce::String::toHexString (juce::Time::currentTimeMillis()));
    dir.createDirectory();

    testZeroOffsetUnchanged();
    testSingleLaneDelayAndOffsets();
    testSampleRatesAndBlockSizes();
    testRepeatAndHeldRelease();
    testRunningVoiceIsNotMoved();
    testPendingCapturesSnapshotAtTrigger();
    testOffsetEditAtTriggerAndRoundRobin();
    testRemovalAndResetKillPending();
    testStoreOffsetAndPersistence (dir);
    testStoreOffsetDrivesAudioAndRemoval (dir);
    testStoreOffsetBeyondHundredMs (dir);
    testPendingHitsSurviveSupportedSettings();

    dir.deleteRecursively();
    checker = nullptr;
    return failures;
}

namespace
{
struct Bus
{
    std::vector<float> left, right;
    int size() const { return (int) left.size(); }
};

Bus makeBus (int n)
{
    Bus b;
    b.left.assign ((size_t) n, 0.0f);
    b.right.assign ((size_t) n, 0.0f);
    return b;
}

Bus process (EffectType type, std::array<float, maxEffectParams> params,
             const Bus& input, double rate, int block = 257)
{
    juce::AudioBuffer<float> buffer (2, juce::jmax (1, block));
    EffectState state;
    prepareEffect (state, rate);
    Bus out = makeBus (input.size());

    for (int start = 0; start < input.size(); start += block)
    {
        const int count = juce::jmin (block, input.size() - start);
        buffer.setSize (2, count, false, false, true);
        buffer.copyFrom (0, 0, input.left.data() + start, count);
        buffer.copyFrom (1, 0, input.right.data() + start, count);
        processEffect (state, type, params, buffer, count);

        for (int i = 0; i < count; ++i)
        {
            out.left[(size_t) (start + i)] = buffer.getSample (0, i);
            out.right[(size_t) (start + i)] = buffer.getSample (1, i);
        }
    }
    return out;
}

Bus processMeasured (std::array<float, maxEffectParams> params,
                     const Bus& input, double rate, int block = 257)
{
    juce::AudioBuffer<float> buffer (2, juce::jmax (1, block));
    EffectState state;
    prepareEffect (state, rate);
    Bus out = makeBus (input.size());

    for (int start = 0; start < input.size(); start += block)
    {
        const int count = juce::jmin (block, input.size() - start);
        buffer.setSize (2, count, false, false, true);
        buffer.copyFrom (0, 0, input.left.data() + start, count);
        buffer.copyFrom (1, 0, input.right.data() + start, count);
        processEffect (state, EffectType::disperser, params, buffer, count, 1);

        for (int i = 0; i < count; ++i)
        {
            out.left[(size_t) (start + i)] = buffer.getSample (0, i);
            out.right[(size_t) (start + i)] = buffer.getSample (1, i);
        }
    }
    return out;
}

double rms (const std::vector<float>& x, int start = 0, int end = -1)
{
    if (end < 0) end = (int) x.size();
    end = juce::jmin (end, (int) x.size());
    if (end <= start) return 0.0;
    double sum = 0.0;
    for (int i = start; i < end; ++i) sum += (double) x[(size_t) i] * x[(size_t) i];
    return std::sqrt (sum / (double) (end - start));
}

double peakOf (const std::vector<float>& x)
{
    double p = 0.0;
    for (auto v : x) p = std::max (p, (double) std::abs (v));
    return p;
}

double diffRms (const Bus& a, const Bus& b)
{
    double sum = 0.0;
    const int n = juce::jmin (a.size(), b.size());
    for (int i = 0; i < n; ++i)
    {
        const double dl = (double) a.left[(size_t) i] - b.left[(size_t) i];
        const double dr = (double) a.right[(size_t) i] - b.right[(size_t) i];
        sum += dl * dl + dr * dr;
    }
    return std::sqrt (sum / (double) (2 * juce::jmax (1, n)));
}

double diffRms (const Rendered& a, const Rendered& b)
{
    double sum = 0.0;
    const int n = juce::jmin ((int) a.left.size(), (int) b.left.size());
    for (int i = 0; i < n; ++i)
    {
        const double dl = (double) a.left[(size_t) i] - b.left[(size_t) i];
        const double dr = (double) a.right[(size_t) i] - b.right[(size_t) i];
        sum += dl * dl + dr * dr;
    }
    return std::sqrt (sum / (double) (2 * juce::jmax (1, n)));
}

Bus makeImpulse (double rate, double seconds = 1.0)
{
    Bus b = makeBus ((int) (seconds * rate));
    b.left[0] = 1.0f;
    b.right[0] = 1.0f;
    return b;
}

Bus makeKick (double rate)
{
    const int n = (int) (0.8 * rate);
    Bus b = makeBus (n);
    unsigned int seed = 0x1234567u;
    auto noise = [&seed]() { seed = seed * 1664525u + 1013904223u; return ((float) (seed >> 8) / 8388608.0f) - 1.0f; };
    double phase = 0.0;

    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate;
        const double f = 42.0 + 95.0 * std::exp (-t * 38.0);
        phase += 2.0 * pi * f / rate;
        const double body = std::sin (phase) * std::exp (-t * 5.5);
        const double click = i < (int) (0.004 * rate) ? noise() * 0.55 * (1.0 - t / 0.004) : 0.0;
        b.left[(size_t) i] = b.right[(size_t) i] = (float) (0.75 * body + click);
    }
    return b;
}

Bus makeSine (double rate, double freq, double seconds, float amplitude)
{
    Bus b = makeBus ((int) (seconds * rate));
    for (int i = 0; i < b.size(); ++i)
        b.left[(size_t) i] = b.right[(size_t) i] =
            (float) (amplitude * std::sin (2.0 * pi * freq * i / rate));
    return b;
}

void dft (const std::vector<float>& x, double freq, double rate, double& re, double& im)
{
    re = im = 0.0;
    const double w = 2.0 * pi * freq / rate;
    for (int i = 0; i < (int) x.size(); ++i)
    {
        re += (double) x[(size_t) i] * std::cos (w * i);
        im -= (double) x[(size_t) i] * std::sin (w * i);
    }
}

double groupDelay (const std::vector<float>& ir, double freq, double rate)
{
    const double delta = 3.0;
    double re1, im1, re2, im2;
    dft (ir, freq - delta, rate, re1, im1);
    dft (ir, freq + delta, rate, re2, im2);
    double p1 = std::atan2 (im1, re1);
    double p2 = std::atan2 (im2, re2);
    while (p2 - p1 > pi) p2 -= 2.0 * pi;
    while (p2 - p1 < -pi) p2 += 2.0 * pi;
    return -(p2 - p1) / (2.0 * pi * 2.0 * delta / rate);
}

double sineGainDb (EffectType type, const std::array<float, maxEffectParams>& params,
                   double freq, double rate, float amplitude)
{
    Bus in = makeSine (rate, freq, 0.5, amplitude);
    Bus out = process (type, params, in, rate, 512);
    const double dry = rms (in.left, (int) (0.15 * rate));
    const double wet = rms (out.left, (int) (0.15 * rate));
    return wet > 1.0e-12 && dry > 1.0e-12 ? 20.0 * std::log10 (wet / dry) : -240.0;
}

std::array<float, maxEffectParams> p (std::initializer_list<float> v)
{
    std::array<float, maxEffectParams> out {};
    int i = 0;
    for (float x : v) if (i < maxEffectParams) out[(size_t) i++] = x;
    return out;
}

void testDisperserRegression()
{
    // Sign convention: a low-frequency setting must delay lows more than highs.
    Bus ir = makeImpulse (48000.0, 1.5);
    const auto user = p ({ 100.0f, 3237.0f, 100.0f });
    Bus wet = process (EffectType::disperser, user, ir, 48000.0);
    const auto gdLow = groupDelay (wet.left, 100.0, 48000.0);
    const auto gdHigh = groupDelay (wet.left, 16000.0, 48000.0);

    CHECK (gdLow > 10.0);
    CHECK (gdHigh < 3.0);
    CHECK (gdLow > gdHigh * 4.0);

    // Magnitude must stay flat (phase-only effect) within 0.02 dB.
    for (double f : { 100.0, 1200.0, 3237.0, 8000.0, 16000.0 })
        CHECK (std::abs (sineGainDb (EffectType::disperser, user, f, 48000.0, 0.2f)) < 0.02);

    // Amount must increase the dispersion monotonically at a low frequency.
    Bus irShort = makeImpulse (48000.0, 1.0);
    double previous = -1.0;
    for (float amount : { 25.0f, 50.0f, 100.0f })
    {
        Bus w = process (EffectType::disperser, p ({ amount, 400.0f, 100.0f }), irShort, 48000.0);
        const double gd = groupDelay (w.left, 100.0, 48000.0);
        CHECK (gd > previous);
        previous = gd;
    }

    // Frequency control: 200 Hz must delay lows more than an 8 kHz setting.
    Bus wLow = process (EffectType::disperser, p ({ 100.0f, 200.0f, 100.0f }), irShort, 48000.0);
    Bus wHigh = process (EffectType::disperser, p ({ 100.0f, 8000.0f, 100.0f }), irShort, 48000.0);
    CHECK (groupDelay (wLow.left, 100.0, 48000.0) > groupDelay (wHigh.left, 100.0, 48000.0) * 10.0);

    // The user's kick must actually change, while remaining finite.
    Bus kick = makeKick (48000.0);
    Bus kickWet = process (EffectType::disperser, user, kick, 48000.0);
    const auto relative = diffRms (kick, kickWet) / juce::jmax (1.0e-9, rms (kick.left));
    CHECK (relative > 0.02); // > -34 dB relative: no longer effectively dead
    CHECK (peakOf (kickWet.left) < 8.0);

    // 0 mix is exact; 0 amount is exact (early-out).
    Bus zeroMix = process (EffectType::disperser, p ({ 100.0f, 3237.0f, 0.0f }), kick, 48000.0);
    CHECK (diffRms (kick, zeroMix) == 0.0);
    Bus zeroAmount = process (EffectType::disperser, p ({ 0.0f, 3237.0f, 100.0f }), kick, 48000.0);
    CHECK (diffRms (kick, zeroAmount) == 0.0);
}

void testTransientRegression()
{
    Bus kick = makeKick (48000.0);
    const auto neutral = p ({ 0.0f, 0.0f, 50.0f });
    const auto attackUp = p ({ 100.0f, 0.0f, 50.0f });
    const auto attackDown = p ({ -100.0f, 0.0f, 50.0f });
    const auto sustainUp = p ({ 0.0f, 100.0f, 50.0f });
    const auto sustainDown = p ({ 0.0f, -100.0f, 50.0f });

    Bus dry = process (EffectType::transientShaper, neutral, kick, 48000.0);
    Bus up = process (EffectType::transientShaper, attackUp, kick, 48000.0);
    Bus down = process (EffectType::transientShaper, attackDown, kick, 48000.0);
    Bus tailUp = process (EffectType::transientShaper, sustainUp, kick, 48000.0);
    Bus tailDown = process (EffectType::transientShaper, sustainDown, kick, 48000.0);

    const auto dryPeak = peakOf (dry.left);
    CHECK (peakOf (up.left) > dryPeak * 1.25);   // attack is audible now
    CHECK (peakOf (down.left) < dryPeak * 0.9);

    const auto tailStart = (int) (0.12 * 48000.0);
    const auto tailEnd = (int) (0.5 * 48000.0);
    CHECK (rms (tailUp.left, tailStart, tailEnd) > rms (dry.left, tailStart, tailEnd) * 1.05);
    CHECK (rms (tailDown.left, tailStart, tailEnd) < rms (dry.left, tailStart, tailEnd) * 0.95);
}

void testOtherEffectsNonNeutralAndSafe()
{
    Bus kick = makeKick (48000.0);
    Bus impulse = makeImpulse (48000.0, 0.3);

    // EQ at +12 dB shelves; default gains are intentionally neutral.
    const auto eqDefault = p ({ 0, 120, 0, 900, 0, 6000 });
    CHECK (diffRms (kick, process (EffectType::eq3, eqDefault, kick, 48000.0)) == 0.0);
    const auto eqBoost = p ({ 12, 120, 6, 900, 9, 6000 });
    CHECK (diffRms (kick, process (EffectType::eq3, eqBoost, kick, 48000.0))
           / juce::jmax (1.0e-9, rms (kick.left)) > 0.05);
    CHECK (sineGainDb (EffectType::eq3, eqBoost, 100.0, 48000.0, 0.2f) > 3.0);

    // Compressor default is non-neutral and compresses louder input more.
    const auto comp = p ({ 100, 100, 50 });
    CHECK (diffRms (kick, process (EffectType::comp3, comp, kick, 48000.0)) > 1.0e-4);
    const auto quiet = sineGainDb (EffectType::comp3, comp, 1000.0, 48000.0, 0.25f);
    const auto loud = sineGainDb (EffectType::comp3, comp, 1000.0, 48000.0, 0.8f);
    CHECK (loud < quiet - 3.0);

    // Saturation default is non-neutral and bounded.
    const auto sat = p ({ 12, 100 });
    Bus saturated = process (EffectType::saturation, sat, kick, 48000.0);
    CHECK (diffRms (kick, saturated) > 1.0e-3);
    CHECK (peakOf (saturated.left) <= 8.0);
}

void testEffectSafetyAndPartition()
{
    const EffectType types[] = { EffectType::transientShaper, EffectType::disperser,
                                 EffectType::eq3, EffectType::comp3, EffectType::saturation };

    for (auto type : types)
    {
        const auto& d = getEffectDescriptor (type);
        std::array<float, maxEffectParams> maxp {};
        for (int i = 0; i < d.numParams; ++i) maxp[(size_t) i] = d.params[(size_t) i].maxValue;

        for (double rate : { 44100.0, 48000.0, 96000.0 })
        {
            Bus in = makeKick (rate);
            in.left[11] = std::numeric_limits<float>::quiet_NaN();
            in.right[12] = std::numeric_limits<float>::infinity();

            Bus a = process (type, maxp, in, rate, 37);
            Bus b = process (type, maxp, in, rate, 512);

            bool finite = true;
            for (int i = 0; i < a.size(); ++i)
                finite = finite && std::isfinite (a.left[(size_t) i]) && std::isfinite (a.right[(size_t) i])
                         && std::abs (a.left[(size_t) i]) <= 8.0f && std::abs (a.right[(size_t) i]) <= 8.0f;

            CHECK (finite);
            CHECK (diffRms (a, b) < 1.0e-6);
        }
    }

    // mix=0 exact bypass for effects that expose a mix control.
    Bus noise = makeKick (48000.0);
    CHECK (diffRms (noise, process (EffectType::disperser, p ({ 100, 8000, 0 }), noise, 48000.0)) == 0.0);
    CHECK (diffRms (noise, process (EffectType::comp3, p ({ 100, 0, 50 }), noise, 48000.0)) == 0.0);
    CHECK (diffRms (noise, process (EffectType::saturation, p ({ 36, 0 }), noise, 48000.0)) == 0.0);
}

std::shared_ptr<Sample> makeKickSample (double rate)
{
    Bus kick = makeKick (rate);
    auto sample = std::make_shared<Sample>();
    sample->buffer.setSize (1, kick.size());
    for (int i = 0; i < kick.size(); ++i)
        sample->buffer.setSample (0, i, kick.left[(size_t) i]);
    sample->sourceSampleRate = rate;
    sample->name = "kick";
    return sample;
}

void testEngineBypassAndSlots (const juce::File& dir)
{
    (void) dir;
    auto kick = makeKickSample (48000.0);
    const std::vector<MidiAt> events { { 0, juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) } };

    auto renderChain = [&] (const FxChainSnapshot* chain)
    {
        Engine engine;
        engine.prepare (48000.0, 512);
        engine.setRepeatEnabled (false);
        engine.setRateHz (1.0f);
        engine.setPlaylist (0, snapshotOf ({ itemFor (kick) }));
        if (chain != nullptr) engine.setLaneChain (0, *chain, 0xffu);
        return render (engine, 6000, 256, events);
    };

    Rendered reference = renderChain (nullptr);
    CHECK (reference.left[0] != 0.0f);

    const EffectType types[] = { EffectType::transientShaper, EffectType::disperser,
                                 EffectType::eq3, EffectType::comp3, EffectType::saturation };

    for (auto type : types)
    {
        const auto& d = getEffectDescriptor (type);
        FxChainSnapshot chain;
        chain.count = 1;
        chain.slots[0].stateIndex = 0;
        chain.slots[0].type = type;
        chain.slots[0].bypassed = true;
        for (int i = 0; i < d.numParams; ++i)
            chain.slots[0].params[(size_t) i] = d.params[(size_t) i].maxValue;

        Rendered bypassed = renderChain (&chain);
        bool exact = true;
        for (size_t i = 0; i < reference.left.size(); ++i)
            exact = exact && reference.left[i] == bypassed.left[i]
                          && reference.right[i] == bypassed.right[i];
        CHECK (exact);

        chain.slots[0].bypassed = false;
        Rendered active = renderChain (&chain);
        CHECK (diffRms (reference, active) > 1.0e-4); // every slot is audible at max

        // Publishing a new chain while the engine is running stays finite and
        // takes effect without touching the voice lifetime.
        Engine live;
        live.prepare (48000.0, 512);
        live.setRepeatEnabled (false);
        live.setPlaylist (0, snapshotOf ({ itemFor (kick) }));
        live.setLaneChain (0, chain, 0xffu);
        auto first = render (live, 1000, 256, events);

        FxChainSnapshot changed = chain;
        changed.slots[0].params[(size_t) 0] = d.params[0].defaultValue;
        live.setLaneChain (0, changed, 0u);
        auto second = render (live, 1000, 256, {});

        bool finite = true;
        for (float v : second.left) finite = finite && std::isfinite (v) && std::abs (v) <= 8.0f;
        CHECK (finite);
        CHECK (second.left[0] != 0.0f);
    }

    // All five slots in one chain, each with its own state index.
    FxChainSnapshot all;
    all.count = 5;
    for (int i = 0; i < 5; ++i)
    {
        all.slots[(size_t) i].stateIndex = i;
        all.slots[(size_t) i].type = types[i];
        const auto& d = getEffectDescriptor (types[i]);
        for (int j = 0; j < d.numParams; ++j)
            all.slots[(size_t) i].params[(size_t) j] = d.params[(size_t) j].maxValue;
    }

    Rendered full = renderChain (&all);
    bool finite = true;
    for (float v : full.left) finite = finite && std::isfinite (v) && std::abs (v) <= 8.0f;
    CHECK (finite);
    CHECK (diffRms (reference, full) > 1.0e-3);
}
} // namespace

void testMeasuredDisperserStoreModel()
{
    Engine engine;
    PlaylistStore store (engine);
    CHECK (store.addFxSlot (0, EffectType::disperser));

    const auto* slot = store.getFxSlot (0, 0);
    CHECK (slot != nullptr);

    if (slot == nullptr)
        return;

    CHECK (slot->modelVersion == 1);
    CHECK (std::abs (slot->param (0) - 16.0f) < 1.0e-6f);
    CHECK (std::abs (slot->param (1) - 200.0f) < 1.0e-6f);
    CHECK (std::abs (slot->param (2) - 100.0f) < 1.0e-6f);
    CHECK (std::abs (slot->param (3) - 0.5f) < 1.0e-6f);

    // Measured slots accept the fourth pinching parameter and clamp in stages.
    CHECK (store.setFxParam (0, slot->id, 3, 8.0f));
    CHECK (std::abs (store.getFxSlotById (0, slot->id)->param (3) - 8.0f) < 1.0e-6f);
    CHECK (store.setFxParam (0, slot->id, 0, 999.0f));
    CHECK (std::abs (store.getFxSlotById (0, slot->id)->param (0) - 32.0f) < 1.0e-6f);
    CHECK (! store.setFxParam (0, slot->id, 4, 1.0f));

    auto state = store.createState();
    juce::ValueTree fx;
    for (int i = 0; i < state.getNumChildren() && ! fx.isValid(); ++i)
        for (int j = 0; j < state.getChild (i).getNumChildren(); ++j)
            if (state.getChild (i).getChild (j).hasType ("FXSLOT"))
            {
                fx = state.getChild (i).getChild (j);
                break;
            }

    CHECK (fx.isValid());
    CHECK ((int) fx.getProperty ("model", -1) == 1);

    // Simulate an old saved slot: no model property, old three-parameter values.
    // It must load as legacy and must not reinterpret p2 as Pinch.
    auto legacy = state.createCopy();
    juce::ValueTree legacyFx;
    for (int i = 0; i < legacy.getNumChildren() && ! legacyFx.isValid(); ++i)
        for (int j = 0; j < legacy.getChild (i).getNumChildren(); ++j)
            if (legacy.getChild (i).getChild (j).hasType ("FXSLOT"))
            {
                legacyFx = legacy.getChild (i).getChild (j);
                break;
            }

    CHECK (legacyFx.isValid());
    legacyFx.removeProperty ("model", nullptr);
    legacyFx.setProperty ("p0", 35.0, nullptr);
    legacyFx.setProperty ("p1", 1200.0, nullptr);
    legacyFx.setProperty ("p2", 80.0, nullptr);
    CHECK (store.restoreState (legacy));

    const auto* oldSlot = store.getFxSlot (0, 0);
    CHECK (oldSlot != nullptr);

    if (oldSlot != nullptr)
    {
        CHECK (oldSlot->modelVersion == 0);
        CHECK (std::abs (oldSlot->param (0) - 35.0f) < 1.0e-6f);
        CHECK (std::abs (oldSlot->param (1) - 1200.0f) < 1.0e-6f);
        CHECK (std::abs (oldSlot->param (2) - 80.0f) < 1.0e-6f);
        CHECK (! store.setFxParam (0, oldSlot->id, 3, 4.0f)); // no Pinch in legacy
        CHECK (store.setFxParam (0, oldSlot->id, 2, 70.0f)); // Mix remains Mix
        CHECK (std::abs (store.getFxSlotById (0, oldSlot->id)->param (2) - 70.0f) < 1.0e-6f);
    }
}

void testMeasuredDisperserReference()
{
    auto referencePath = juce::SystemStats::getEnvironmentVariable (
        "SHOOTER_DISPERSER_REFERENCE_DIR", {});
    auto manifestPath = juce::SystemStats::getEnvironmentVariable (
        "SHOOTER_DISPERSER_MANIFEST", {});

    if (referencePath.isEmpty())
        referencePath = "/home/randomaccessmemories/.hermes/cache/scratch/kilo-reference-data/matrix";
    if (manifestPath.isEmpty())
        manifestPath = "/home/randomaccessmemories/.hermes/cache/scratch/disperser-probe/manifest-initial-system.json";

    const juce::File referenceDir (referencePath);
    const juce::File manifestFile (manifestPath);

    if (! referenceDir.isDirectory() || ! manifestFile.existsAsFile())
    {
        std::printf ("DISPERSER_REFERENCE_SKIP: reference matrix not present\n");
        return;
    }

    const auto parsed = juce::JSON::parse (manifestFile);
    const auto* root = parsed.getDynamicObject();
    const auto* cases = root != nullptr ? root->getProperty ("cases").getArray() : nullptr;

    if (cases == nullptr || cases->isEmpty())
    {
        CHECK (false);
        return;
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    auto readWav = [&] (const juce::File& file, juce::AudioBuffer<float>& buffer) -> bool
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

        if (reader == nullptr || reader->lengthInSamples <= 0)
            return false;

        buffer.setSize (2, (int) reader->lengthInSamples);
        buffer.clear();
        reader->read (&buffer, 0, (int) reader->lengthInSamples, 0, true, true);
        return true;
    };

    int checkedCases = 0;
    double worstActive = 0.0;
    double worstPeak = 0.0;

    for (int caseIndex = 0; caseIndex < cases->size(); ++caseIndex)
    {
        const auto* c = (*cases)[caseIndex].getDynamicObject();

        if (c == nullptr)
            continue;

        const auto sampleRate = (double) c->getProperty ("sampleRate");
        const auto blockSize = juce::jlimit (16, 4096, (int) c->getProperty ("blockSize"));
        const auto* params = c->getProperty ("params").getDynamicObject();

        if (params == nullptr || sampleRate <= 0.0)
            continue;

        const auto amountNormalized = (float) (double) params->getProperty ("0");
        const auto frequencyNormalized = (float) (double) params->getProperty ("1");
        const auto pinchNormalized = (float) (double) params->getProperty ("2");
        const auto amount = juce::jlimit (0.0f, 32.0f, amountNormalized * 32.0f);
        const auto frequency = juce::jlimit (20.0f, 20000.0f,
                                             20.0f * std::pow (1000.0f, frequencyNormalized));
        const auto pinch = juce::jlimit (0.5f, 16.0f,
                                         0.5f + 15.5f * std::pow (pinchNormalized, 4.0f));

        juce::AudioBuffer<float> input;
        juce::AudioBuffer<float> reference;

        const auto prefix = "case_" + juce::String (caseIndex).paddedLeft ('0', 3);
        if (! readWav (referenceDir.getChildFile (prefix + "_input.wav"), input)
            || ! readWav (referenceDir.getChildFile (prefix + "_output.wav"), reference))
            continue;

        const int frames = juce::jmin (input.getNumSamples(), reference.getNumSamples());
        std::array<float, maxEffectParams> p {};
        p[0] = amount;
        p[1] = frequency;
        p[2] = 100.0f; // reference is pure wet; Shooter mix stays separate
        p[3] = pinch;

        EffectState state;
        prepareEffect (state, sampleRate);
        juce::AudioBuffer<float> rendered (2, frames);
        rendered.clear();
        juce::AudioBuffer<float> work (2, blockSize);

        for (int start = 0; start < frames; start += blockSize)
        {
            const int count = juce::jmin (blockSize, frames - start);
            work.setSize (2, count, false, false, true);
            work.copyFrom (0, 0, input, 0, start, count);
            work.copyFrom (1, 0, input, 1, start, count);
            processEffect (state, EffectType::disperser, p, work, count, 1);

            for (int ch = 0; ch < 2; ++ch)
                rendered.copyFrom (ch, start, work, ch, 0, count);
        }

        // The reference plugin gates its output to exact zero after its tail.
        // Compare over the active support, and report the unobservable model
        // tail separately; this is why a full-file RMS alone is misleading.
        int lastNonZero = -1;
        for (int i = frames - 1; i >= 0; --i)
            if (reference.getSample (0, i) != 0.0f || reference.getSample (1, i) != 0.0f)
            {
                lastNonZero = i;
                break;
            }

        if (lastNonZero < 0)
        {
            CHECK (false);
            continue;
        }

        double errorEnergy = 0.0;
        double referenceEnergy = 0.0;
        double peakError = 0.0;
        double referencePeak = 0.0;

        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i <= lastNonZero; ++i)
            {
                const double expected = reference.getSample (ch, i);
                const double actual = rendered.getSample (ch, i);
                const double error = expected - actual;
                errorEnergy += error * error;
                referenceEnergy += expected * expected;
                peakError = std::max (peakError, std::abs (error));
                referencePeak = std::max (referencePeak, std::abs (expected));
            }

        const auto activeRelative = std::sqrt (errorEnergy / juce::jmax (1.0e-30, referenceEnergy));
        const auto peakRelative = peakError / juce::jmax (1.0e-30, referencePeak);
        double tailEnergy = 0.0;
        int tailSamples = 0;

        for (int ch = 0; ch < 2; ++ch)
            for (int i = lastNonZero + 1; i < frames; ++i)
            {
                const auto value = rendered.getSample (ch, i);
                tailEnergy += (double) value * value;
                ++tailSamples;
            }

        const auto tailRms = tailSamples > 0 ? std::sqrt (tailEnergy / (double) tailSamples) : 0.0;
        worstActive = std::max (worstActive, activeRelative);
        worstPeak = std::max (worstPeak, peakRelative);
        ++checkedCases;

        std::printf ("DISPERSER_METRIC case=%02d active_rms_rel=%.9g peak_rel=%.9g tail_rms=%.9g last_nonzero=%d\n",
                     caseIndex, activeRelative, peakRelative, tailRms, lastNonZero);

        // Static matrix tolerance. The remaining error is float coefficient
        // quantization plus the reference's exact-zero tail gate, not a fitted
        // per-case correction.
        CHECK (activeRelative < 2.0e-3);
        CHECK (peakRelative < 5.0e-3);
    }

    std::printf ("DISPERSER_METRIC_SUMMARY cases=%d worst_active_rel=%.9g worst_peak_rel=%.9g\n",
                 checkedCases, worstActive, worstPeak);

    CHECK (checkedCases >= 20);
}

void testMeasuredDisperserDynamicSafety()
{
    const auto& descriptor = getEffectDescriptorForModel (EffectType::disperser, 1);
    CHECK (descriptor.numParams == 4);
    CHECK (std::abs (descriptor.params[0].maxValue - 32.0f) < 1.0e-6f);
    CHECK (std::abs (descriptor.params[1].minValue - 20.0f) < 1.0e-6f);
    CHECK (std::abs (descriptor.params[1].maxValue - 20000.0f) < 1.0e-6f);
    CHECK (std::abs (descriptor.params[3].minValue - 0.5f) < 1.0e-6f);
    CHECK (std::abs (descriptor.params[3].maxValue - 16.0f) < 1.0e-6f);

    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        EffectState state;
        prepareEffect (state, rate);
        std::array<float, maxEffectParams> p { 16.0f, 3237.0f, 100.0f, 0.5f };
        juce::AudioBuffer<float> buffer (2, 257);

        bool finite = true;
        for (int block = 0; block < 20; ++block)
        {
            buffer.clear();
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                buffer.setSample (0, i, std::sin ((float) (i + block * 257) * 0.031f) * 0.2f);

            p[0] = (float) ((block * 7) % 33);
            p[1] = 20.0f * std::pow (1000.0f, (float) ((block * 13) % 100) / 100.0f);
            p[3] = 0.5f + 15.5f * std::pow ((float) ((block * 11) % 100) / 100.0f, 4.0f);
            processEffect (state, EffectType::disperser, p, buffer, buffer.getNumSamples(), 1);

            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < buffer.getNumSamples(); ++i)
                {
                    const auto v = buffer.getSample (ch, i);
                    finite = finite && std::isfinite (v) && std::abs (v) <= 8.0f;
                }
        }

        CHECK (finite);

        // Static measured processing is block-partition invariant.
        Bus impulse = makeImpulse (rate, 1.0);
        const std::array<float, maxEffectParams> fixed { 16.0f, 3237.0f, 100.0f, 1.5f };
        const auto a = processMeasured (fixed, impulse, rate, 37);
        const auto b = processMeasured (fixed, impulse, rate, 512);
        CHECK (diffRms (a, b) < 1.0e-9);

        auto mixZero = fixed;
        mixZero[2] = 0.0f;
        CHECK (diffRms (impulse, processMeasured (mixZero, impulse, rate, 257)) == 0.0);

        auto amountZero = fixed;
        amountZero[0] = 0.0f;
        CHECK (diffRms (impulse, processMeasured (amountZero, impulse, rate, 257)) == 0.0);

        auto bad = fixed;
        bad[0] = std::numeric_limits<float>::quiet_NaN();
        bad[1] = std::numeric_limits<float>::infinity();
        bad[2] = std::numeric_limits<float>::quiet_NaN();
        bad[3] = std::numeric_limits<float>::infinity();
        const auto safe = processMeasured (bad, impulse, rate, 257);
        bool safeFinite = true;
        for (float v : safe.left)
            safeFinite = safeFinite && std::isfinite (v) && std::abs (v) <= 8.0f;
        CHECK (safeFinite);
    }

    // Maximum-order low-frequency high-Q state must remain finite and bounded
    // over a long tail, without unbounded allocation or NaN growth.
    Bus longImpulse = makeImpulse (48000.0, 5.0);
    const auto tail = processMeasured ({ 32.0f, 20.0f, 100.0f, 16.0f }, longImpulse, 48000.0, 512);
    bool tailFinite = true;
    for (float v : tail.left)
        tailFinite = tailFinite && std::isfinite (v) && std::abs (v) <= 8.0f;
    CHECK (tailFinite);
}

int runEffectRegressionTests (CheckFn fn)
{
    checker = fn;
    failures = 0;

    testDisperserRegression();
    testTransientRegression();
    testOtherEffectsNonNeutralAndSafe();
    testEffectSafetyAndPartition();
    testEngineBypassAndSlots (juce::File());

    checker = nullptr;
    return failures;
}

int runMeasuredDisperserTests (CheckFn fn)
{
    checker = fn;
    failures = 0;

    testMeasuredDisperserReference();
    testMeasuredDisperserDynamicSafety();
    testMeasuredDisperserStoreModel();

    checker = nullptr;
    return failures;
}
} // namespace shooter_audit
