#include "Dsp.h"
#include "Engine.h"
#include "PluginEditor.h"
#include "PresetLibrary.h"
#include "Processor.h"
#include "Selection.h"
#include "ShooterAudioAudit.h"
#include "TransientDetector.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <vector>

using namespace shooter;

namespace
{
int failures = 0;
int checks = 0;

void check (bool condition, const char* expression, int line)
{
    ++checks;

    if (! condition)
    {
        ++failures;
        std::cout << "FAIL line " << line << ": " << expression << std::endl;
    }
}

#define CHECK(cond) check ((cond), #cond, __LINE__)

using SamplePtr = std::shared_ptr<const Sample>;

juce::File makeWav (const juce::File& dir, const juce::String& name, double sampleRate, int frames,
                    float amplitude, int channels = 1)
{
    juce::WavAudioFormat wav;
    auto file = dir.getChildFile (name);
    file.deleteFile();

    std::unique_ptr<juce::FileOutputStream> stream (file.createOutputStream());

    if (stream == nullptr)
        return {};

    std::unique_ptr<juce::AudioFormatWriter> writer (
        wav.createWriterFor (stream.get(), sampleRate, (unsigned int) channels, 24, {}, 0));

    if (writer == nullptr)
        return {};

    stream.release();

    juce::AudioBuffer<float> buffer (channels, frames);
    buffer.clear();

    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < frames; ++i)
            buffer.setSample (ch, i, ch == 0 ? amplitude : -amplitude);

    writer->writeFromAudioSampleBuffer (buffer, 0, frames);
    writer->flush();

    return file;
}

juce::File makeRampWav (const juce::File& dir, const juce::String& name, int frames)
{
    juce::WavAudioFormat wav;
    auto file = dir.getChildFile (name);
    file.deleteFile();

    std::unique_ptr<juce::FileOutputStream> stream (file.createOutputStream());

    if (stream == nullptr)
        return {};

    std::unique_ptr<juce::AudioFormatWriter> writer (
        wav.createWriterFor (stream.get(), 48000.0, 1, 24, {}, 0));

    if (writer == nullptr)
        return {};

    stream.release();

    juce::AudioBuffer<float> buffer (1, frames);

    for (int i = 0; i < frames; ++i)
        buffer.setSample (0, i, 0.1f + 0.2f * (float) i / (float) juce::jmax (1, frames - 1));

    writer->writeFromAudioSampleBuffer (buffer, 0, frames);
    writer->flush();
    return file;
}

/** One synthetic hit for detector fixtures. channel < 0 means every channel. */
struct OnsetSpec
{
    int frame = 0;
    float amplitude = 1.0f;
    int channel = -1;
};

/** A decaying cosine burst: the first sample is the peak, so the exact onset is
    the specified frame and a half-peak refinement has an unambiguous answer. */
juce::AudioBuffer<float> makeOnsetBuffer (int channels, int frames,
                                          const std::vector<OnsetSpec>& onsets,
                                          int decayFrames = 480)
{
    juce::AudioBuffer<float> buffer (channels, frames);
    buffer.clear();

    for (const auto& onset : onsets)
    {
        if (onset.frame < 0 || onset.frame >= frames)
            continue;

        for (int channel = 0; channel < channels; ++channel)
        {
            if (onset.channel >= 0 && channel != onset.channel)
                continue;

            for (int i = 0; i < decayFrames && onset.frame + i < frames; ++i)
                buffer.setSample (channel, onset.frame + i,
                                  onset.amplitude
                                      * std::exp (-6.0f * (float) i / (float) decayFrames)
                                      * std::cos (0.35f * (float) i));
        }
    }

    return buffer;
}

juce::File makeTransientWav (const juce::File& dir, const juce::String& name,
                             double sampleRate, int frames, int channels,
                             const std::vector<OnsetSpec>& onsets, int decayFrames = 480)
{
    juce::WavAudioFormat wav;
    auto file = dir.getChildFile (name);
    file.deleteFile();

    std::unique_ptr<juce::FileOutputStream> stream (file.createOutputStream());

    if (stream == nullptr)
        return {};

    std::unique_ptr<juce::AudioFormatWriter> writer (
        wav.createWriterFor (stream.get(), sampleRate, (unsigned int) channels, 24, {}, 0));

    if (writer == nullptr)
        return {};

    stream.release();

    auto buffer = makeOnsetBuffer (channels, frames, onsets, decayFrames);
    writer->writeFromAudioSampleBuffer (buffer, 0, frames);
    writer->flush();
    return file;
}

SamplePtr loadSample (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
        return {};

    auto sample = std::make_shared<Sample>();
    sample->sourceSampleRate = reader->sampleRate;
    sample->name = file.getFileName();
    sample->path = file.getFullPathName();

    const auto channels = juce::jlimit (1, 2, (int) reader->numChannels);
    sample->buffer.setSize (channels, (int) reader->lengthInSamples);
    sample->buffer.clear();

    if (! reader->read (&sample->buffer, 0, (int) reader->lengthInSamples, 0, true, channels > 1))
        return {};

    return sample;
}

PlaybackItem itemFor (const SamplePtr& sample)
{
    PlaybackItem item;
    item.sample = sample.get();
    return item;
}

std::shared_ptr<const Snapshot> makeSnapshot (const std::vector<PlaybackItem>& items)
{
    auto snapshot = std::make_shared<Snapshot>();
    snapshot->items = items;
    return snapshot;
}

struct RenderOptions
{
    int blockSize = 512;
    int noteOnAt = 0;
    int noteOffAt = -1;
    int note = 60;
};

struct Rendered
{
    std::vector<float> left;
    std::vector<float> right;
};

Rendered render (Engine& engine, int totalFrames, RenderOptions options)
{
    Rendered output;
    output.left.reserve ((size_t) totalFrames);
    output.right.reserve ((size_t) totalFrames);

    for (int position = 0; position < totalFrames; position += options.blockSize)
    {
        const auto numSamples = juce::jmin (options.blockSize, totalFrames - position);

        juce::AudioBuffer<float> buffer (2, numSamples);
        buffer.clear();

        juce::MidiBuffer midi;

        if (options.noteOnAt >= position && options.noteOnAt < position + numSamples)
            midi.addEvent (juce::MidiMessage::noteOn (1, options.note, (juce::uint8) 100),
                           options.noteOnAt - position);

        if (options.noteOffAt >= position && options.noteOffAt < position + numSamples)
            midi.addEvent (juce::MidiMessage::noteOff (1, options.note),
                           options.noteOffAt - position);

        engine.process (buffer, midi);

        for (int i = 0; i < numSamples; ++i)
        {
            output.left.push_back (buffer.getSample (0, i));
            output.right.push_back (buffer.getSample (1, i));
        }
    }

    return output;
}

std::vector<int> onsetPositions (const std::vector<float>& audio, float threshold = 1.0e-4f)
{
    std::vector<int> positions;
    float previous = 0.0f;

    for (int i = 0; i < (int) audio.size(); ++i)
    {
        if (previous == 0.0f && std::abs (audio[(size_t) i]) > threshold)
            positions.push_back (i);

        previous = audio[(size_t) i];
    }

    return positions;
}

void checkNear (int line, float actual, float expected, float tolerance = 1.0e-4f)
{
    ++checks;

    if (std::abs (actual - expected) > tolerance)
    {
        ++failures;
        std::cout << "FAIL line " << line << ": expected " << expected << " got " << actual << std::endl;
    }
}

#define CHECK_NEAR(...) checkNear (__LINE__, __VA_ARGS__)

void testSimultaneousTrigger (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (8.0f);
    engine.setRepeatEnabled (true);
    engine.setGainDb (0.0f);

    auto transient = loadSample (makeWav (dir, "transient_1.wav", 48000.0, 64, 0.05f));
    auto kick = loadSample (makeWav (dir, "kick_1.wav", 48000.0, 64, 0.10f));
    auto mech = loadSample (makeWav (dir, "mech_1.wav", 48000.0, 64, 0.15f));
    auto tail = loadSample (makeWav (dir, "tail_1.wav", 48000.0, 64, 0.20f));

    CHECK (transient != nullptr);
    CHECK (kick != nullptr);
    CHECK (mech != nullptr);
    CHECK (tail != nullptr);

    engine.setPlaylist (0, makeSnapshot ({ itemFor (transient) }));
    engine.setPlaylist (1, makeSnapshot ({ itemFor (kick) }));
    engine.setPlaylist (2, makeSnapshot ({ itemFor (mech) }));
    engine.setPlaylist (3, makeSnapshot ({ itemFor (tail) }));

    auto audio = render (engine, 64, {});

    CHECK_NEAR (audio.left[0], 0.5f);
    CHECK_NEAR (audio.left[10], 0.5f);

    for (int p = 0; p < 4; ++p)
        CHECK (engine.getPlayhead (p) == 1u);
}

void testIndependentRoundRobin (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (8.0f);
    engine.setRepeatEnabled (true);

    auto a = loadSample (makeWav (dir, "transient_a.wav", 48000.0, 64, 0.05f));
    auto b = loadSample (makeWav (dir, "transient_b.wav", 48000.0, 64, 0.25f));
    auto kick = loadSample (makeWav (dir, "kick_rr.wav", 48000.0, 64, 0.10f));
    auto mech = loadSample (makeWav (dir, "mech_rr.wav", 48000.0, 64, 0.15f));
    auto tail = loadSample (makeWav (dir, "tail_rr.wav", 48000.0, 64, 0.20f));

    engine.setPlaylist (0, makeSnapshot ({ itemFor (a), itemFor (b) }));
    engine.setPlaylist (1, makeSnapshot ({ itemFor (kick) }));
    engine.setPlaylist (2, makeSnapshot ({ itemFor (mech) }));
    engine.setPlaylist (3, makeSnapshot ({ itemFor (tail) }));

    auto audio = render (engine, 6200, {});

    CHECK_NEAR (audio.left[0], 0.5f);
    CHECK_NEAR (audio.left[6000], 0.7f);
    CHECK (engine.getPlayhead (0) == 2u);
    CHECK (engine.getPlayhead (1) == 2u);
    CHECK (engine.getPlayhead (2) == 2u);
    CHECK (engine.getPlayhead (3) == 2u);
}

void testRepeatTiming (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (10.0f);
    engine.setRepeatEnabled (true);

    auto a = loadSample (makeWav (dir, "timing_a.wav", 48000.0, 100, 0.05f));
    engine.setPlaylist (0, makeSnapshot ({ itemFor (a) }));

    auto audio = render (engine, 48000, {});
    auto onsets = onsetPositions (audio.left);

    CHECK ((int) onsets.size() == 10);

    for (int i = 0; i < (int) onsets.size(); ++i)
        CHECK (onsets[(size_t) i] == i * 4800);
}

void testRepeatIntervalAcrossHundredMs (const juce::File& dir)
{
    // Cadence is a trigger interval, not the per-playlist offset. The native
    // range 0.5..30 Hz spans 2 s down to 33.3 ms, so repeats must be exact on
    // both sides of 100 ms (48 Hz would be 20.8 ms and is out of range).
    struct Case
    {
        float hz;
        int interval;
        const char* name;
    };

    const Case cases[] = { { 30.0f, 1600, "repeat_30hz.wav" },
                           { 12.0f, 4000, "repeat_12hz.wav" },
                           { 9.6f, 5000, "repeat_9_6hz.wav" } };

    for (const auto& c : cases)
    {
        Engine engine;
        engine.prepare (48000.0, 512);
        engine.setRateHz (c.hz);
        engine.setRepeatEnabled (true);

        auto a = loadSample (makeWav (dir, c.name, 48000.0, 100, 0.05f));
        engine.setPlaylist (0, makeSnapshot ({ itemFor (a) }));

        auto audio = render (engine, c.interval * 5 + 64, {});
        auto onsets = onsetPositions (audio.left);

        CHECK ((int) onsets.size() >= 4);

        for (int i = 0; i < (int) onsets.size(); ++i)
            CHECK (onsets[(size_t) i] == i * c.interval);
    }
}


struct HitPeak
{
    float left = 0.0f;
    float right = 0.0f;
};

HitPeak hitBoth (Engine& engine, int note, int frames = 256)
{
    juce::AudioBuffer<float> buffer (2, frames);
    buffer.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
    engine.process (buffer, midi);

    HitPeak peak { buffer.getMagnitude (0, 0, frames), buffer.getMagnitude (1, 0, frames) };

    juce::AudioBuffer<float> silence (2, frames);
    silence.clear();
    juce::MidiBuffer off;
    off.addEvent (juce::MidiMessage::noteOff (1, note), 0);
    engine.process (silence, off);
    return peak;
}

int classifyPeak (float peak)
{
    if (std::abs (peak - 0.10f) < 0.02f) return 0;
    if (std::abs (peak - 0.20f) < 0.02f) return 1;
    if (std::abs (peak - 0.30f) < 0.02f) return 2;
    return -1;
}

void testPlaylistModes (const juce::File& dir)
{
    auto a = loadSample (makeWav (dir, "mode_a.wav", 48000.0, 100, 0.10f));
    auto b = loadSample (makeWav (dir, "mode_b.wav", 48000.0, 100, 0.20f));
    auto c = loadSample (makeWav (dir, "mode_c.wav", 48000.0, 100, 0.30f));
    CHECK (a != nullptr && b != nullptr && c != nullptr);

    if (a == nullptr || b == nullptr || c == nullptr)
        return;

    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRepeatEnabled (false);
    engine.setRateHz (1.0f);
    engine.setPlaylist (0, makeSnapshot ({ itemFor (a), itemFor (b), itemFor (c) }));

    engine.setLaneMode (0, PlaylistMode::sequence);
    const float expected[] = { 0.10f, 0.20f, 0.30f, 0.10f, 0.20f, 0.30f };

    for (int i = 0; i < 6; ++i)
        CHECK_NEAR (hitBoth (engine, 60).left, expected[i], 0.01f);

    // Random draws uniformly from the same list, without following the cursor.
    engine.setLaneMode (0, PlaylistMode::random);
    int counts[3] = { 0, 0, 0 };
    int deviations = 0;
    bool inSet = true;

    for (int i = 0; i < 80; ++i)
    {
        const auto peak = hitBoth (engine, 60).left;
        const auto index = classifyPeak (peak);
        inSet = inSet && index >= 0;

        if (index >= 0)
            ++counts[index];

        if (std::abs (peak - expected[i % 3]) > 0.01f)
            ++deviations;
    }

    CHECK (inSet);
    CHECK (counts[0] > 0 && counts[1] > 0 && counts[2] > 0);
    CHECK (deviations > 0);

    // Random leaves the sequence cursor untouched, so Sequence resumes at c.
    Engine resume;
    resume.prepare (48000.0, 512);
    resume.setRepeatEnabled (false);
    resume.setPlaylist (0, makeSnapshot ({ itemFor (a), itemFor (b), itemFor (c) }));
    resume.setLaneMode (0, PlaylistMode::sequence);
    CHECK_NEAR (hitBoth (resume, 60).left, 0.10f, 0.01f);
    CHECK_NEAR (hitBoth (resume, 60).left, 0.20f, 0.01f);
    resume.setLaneMode (0, PlaylistMode::random);

    for (int i = 0; i < 6; ++i)
        (void) hitBoth (resume, 60);

    resume.setLaneMode (0, PlaylistMode::sequence);
    CHECK_NEAR (hitBoth (resume, 60).left, 0.30f, 0.01f);

    // Lanes are independent: sequence on the left, random on the right.
    Engine independent;
    independent.setLaneMix (0, 0.0f, -1.0f);
    independent.setLaneMix (1, 0.0f, 1.0f);
    independent.prepare (48000.0, 512);
    independent.setRepeatEnabled (false);
    independent.setPlaylist (0, makeSnapshot ({ itemFor (a), itemFor (b), itemFor (c) }));
    independent.setPlaylist (1, makeSnapshot ({ itemFor (a), itemFor (b), itemFor (c) }));
    independent.setLaneMode (0, PlaylistMode::sequence);
    independent.setLaneMode (1, PlaylistMode::random);

    bool rightInSet = true;
    bool rightSawTwo = false;
    int rightFirst = -1;

    for (int i = 0; i < 30; ++i)
    {
        const auto peak = hitBoth (independent, 60);
        CHECK_NEAR (peak.left, expected[i % 3], 0.01f);
        const auto index = classifyPeak (peak.right);
        rightInSet = rightInSet && index >= 0;

        if (rightFirst < 0)
            rightFirst = index;
        else if (index != rightFirst)
            rightSawTwo = true;
    }

    CHECK (rightInSet);
    CHECK (rightSawTwo);

    // A random hit captured at trigger time still honours the lane offset.
    Engine delayed;
    delayed.prepare (48000.0, 512);
    delayed.setRepeatEnabled (false);
    delayed.setPlaylist (0, makeSnapshot ({ itemFor (a), itemFor (b), itemFor (c) }));
    delayed.setLaneMode (0, PlaylistMode::random);
    delayed.setLaneOffsetMs (0, 100.0);
    RenderOptions offsetOptions;
    offsetOptions.blockSize = 256;
    const auto delayedAudio = render (delayed, 6000, offsetOptions);
    const auto delayedOnsets = onsetPositions (delayedAudio.left);
    CHECK (! delayedOnsets.empty() && delayedOnsets[0] == 4800);
    CHECK (classifyPeak (delayedAudio.left[4800]) >= 0);

    // Held repeat keeps re-drawing and varies across hits.
    Engine repeated;
    repeated.prepare (48000.0, 512);
    repeated.setRepeatEnabled (true);
    repeated.setRateHz (30.0f);
    repeated.setPlaylist (0, makeSnapshot ({ itemFor (a), itemFor (b), itemFor (c) }));
    repeated.setLaneMode (0, PlaylistMode::random);
    const auto repeatedAudio = render (repeated, 33000, {});
    const auto repeatedOnsets = onsetPositions (repeatedAudio.left);
    CHECK ((int) repeatedOnsets.size() >= 18);
    bool repeatInSet = true;
    bool repeatSawTwo = false;
    int repeatFirst = -1;

    for (int position : repeatedOnsets)
    {
        const auto index = classifyPeak (repeatedAudio.left[(size_t) position]);
        repeatInSet = repeatInSet && index >= 0;

        if (repeatFirst < 0)
            repeatFirst = index;
        else if (index != repeatFirst)
            repeatSawTwo = true;
    }

    CHECK (repeatInSet);
    CHECK (repeatSawTwo);

    // Preview uses the same trigger path and therefore the same random mode.
    Engine preview;
    preview.prepare (48000.0, 512);
    preview.setRepeatEnabled (false);
    preview.setPlaylist (0, makeSnapshot ({ itemFor (a), itemFor (b), itemFor (c) }));
    preview.setLaneMode (0, PlaylistMode::random);
    bool previewInSet = true;
    bool previewSawTwo = false;
    int previewFirst = -1;

    for (int i = 0; i < 20; ++i)
    {
        preview.setPreviewHeld (true);
        juce::AudioBuffer<float> held (2, 256);
        held.clear();
        juce::MidiBuffer none;
        preview.process (held, none);
        const auto index = classifyPeak (held.getMagnitude (0, 0, 256));
        previewInSet = previewInSet && index >= 0;

        if (previewFirst < 0)
            previewFirst = index;
        else if (index != previewFirst)
            previewSawTwo = true;

        preview.setPreviewHeld (false);
        juce::AudioBuffer<float> released (2, 256);
        released.clear();
        preview.process (released, none);
    }

    CHECK (previewInSet);
    CHECK (previewSawTwo);
}

void testPlaylistModePersistence (const juce::File& dir)
{
    auto a = makeWav (dir, "mode_persist_a.wav", 48000.0, 4800, 0.10f);
    auto b = makeWav (dir, "mode_persist_b.wav", 48000.0, 4800, 0.20f);
    CHECK (a.existsAsFile() && b.existsAsFile());

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    CHECK (store.addCustomPlaylist ("Random Lane") == 4);
    store.addFiles (0, juce::StringArray { a.getFullPathName() });
    store.addFiles (4, juce::StringArray { b.getFullPathName() });
    CHECK (store.setPlaylistMode (0, PlaylistMode::random));
    CHECK (store.setPlaylistMode (4, PlaylistMode::random));
    CHECK (store.getPlaylistMode (0) == PlaylistMode::random);
    CHECK (store.getPlaylistMode (4) == PlaylistMode::random);
    CHECK (processor.getEngine().getLaneMode (store.getLaneId (0)) == PlaylistMode::random);
    CHECK (processor.getEngine().getLaneMode (store.getLaneId (4)) == PlaylistMode::random);
    CHECK (! store.setPlaylistMode (99, PlaylistMode::random));
    CHECK (store.setPlaylistMode (0, PlaylistMode::random)); // no-op success

    // A legacy state without the optional property restores as Sequence.
    auto legacy = store.createState().createCopy();

    for (int i = 0; i < legacy.getNumChildren(); ++i)
        legacy.getChild (i).removeProperty ("mode", nullptr);

    Engine legacyEngine;
    PlaylistStore legacyStore (legacyEngine);
    CHECK (legacyStore.restoreState (legacy));

    for (int i = 0; i < legacyStore.getNumPlaylists(); ++i)
        CHECK (legacyStore.getPlaylistMode (i) == PlaylistMode::sequence);

    // Project state keeps both modes in a fresh processor.
    juce::MemoryBlock block;
    processor.getStateInformation (block);
    ShooterAudioProcessor restored;
    restored.setStateInformation (block.getData(), (int) block.getSize());
    auto& restoredStore = restored.getStore();
    CHECK (restoredStore.getPlaylistMode (0) == PlaylistMode::random);
    CHECK (restoredStore.getPlaylistMode (4) == PlaylistMode::random);
    CHECK (restoredStore.getPlaylistMode (1) == PlaylistMode::sequence);
    CHECK (restored.getEngine().getLaneMode (restoredStore.getLaneId (0)) == PlaylistMode::random);
    CHECK (restored.getEngine().getLaneMode (restoredStore.getLaneId (4)) == PlaylistMode::random);

    restored.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    buffer.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    restored.processBlock (buffer, midi);
    CHECK (buffer.getMagnitude (0, 0, 512) > 0.0f);
    CHECK (restored.getEngine().getPlayhead (restoredStore.getLaneId (0)) == 0u); // random does not advance
    CHECK (restored.getEngine().getPlayhead (restoredStore.getLaneId (4)) == 0u);

    // Preset state keeps the modes too.
    const auto presetRoot = dir.getChildFile ("ModePresets");
    PresetLibrary library (presetRoot);
    CHECK (library.save ("User", "Mode Kit", processor.createPresetState()).wasOk());
    const auto presets = library.scan();
    CHECK (presets.size() == 1);

    if (! presets.isEmpty())
    {
        ShooterAudioProcessor presetRestored;
        presetRestored.getPresetLibrary().setRootDirectory (presetRoot);
        CHECK (presetRestored.loadPreset (presets[0].file).wasOk());
        auto& presetStore = presetRestored.getStore();
        CHECK (presetStore.getPlaylistMode (0) == PlaylistMode::random);
        CHECK (presetStore.getPlaylistMode (4) == PlaylistMode::random);
        CHECK (presetStore.getPlaylistMode (1) == PlaylistMode::sequence);
        CHECK (presetRestored.getEngine().getLaneMode (presetStore.getLaneId (0)) == PlaylistMode::random);
    }
}

void testReleaseStopsNewHits (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (10.0f);
    engine.setRepeatEnabled (true);

    auto a = loadSample (makeWav (dir, "release_a.wav", 48000.0, 100, 0.25f));
    engine.setPlaylist (0, makeSnapshot ({ itemFor (a) }));

    RenderOptions options;
    options.noteOffAt = 10000;

    auto audio = render (engine, 30000, options);
    auto onsets = onsetPositions (audio.left);

    CHECK ((int) onsets.size() == 3);
    CHECK (onsets[0] == 0);
    CHECK (onsets[1] == 4800);
    CHECK (onsets[2] == 9600);

    CHECK (std::abs (audio.left[9699]) > 0.1f);
    CHECK_NEAR (audio.left[9700], 0.0f);
}

void testOneShotMode (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (10.0f);
    engine.setRepeatEnabled (false);

    auto a = loadSample (makeWav (dir, "oneshot_a.wav", 48000.0, 100, 0.25f));
    engine.setPlaylist (0, makeSnapshot ({ itemFor (a) }));

    auto audio = render (engine, 20000, {});
    auto onsets = onsetPositions (audio.left);

    CHECK ((int) onsets.size() == 1);
    CHECK (onsets[0] == 0);
}

void testEmptyPlaylistsIgnored (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (8.0f);
    engine.setRepeatEnabled (true);

    auto mech = loadSample (makeWav (dir, "mech_only.wav", 48000.0, 64, 0.3f));
    engine.setPlaylist (2, makeSnapshot ({ itemFor (mech) }));

    auto audio = render (engine, 64, {});

    CHECK_NEAR (audio.left[0], 0.3f);
    CHECK (engine.getPlayhead (0) == 0u);
    CHECK (engine.getPlayhead (1) == 0u);
    CHECK (engine.getPlayhead (2) == 1u);
    CHECK (engine.getPlayhead (3) == 0u);
}

void testTailFinishesAfterRelease (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (2.0f);
    engine.setRepeatEnabled (true);

    auto a = loadSample (makeWav (dir, "long_tail.wav", 48000.0, 1000, 0.4f));
    engine.setPlaylist (0, makeSnapshot ({ itemFor (a) }));

    RenderOptions options;
    options.noteOffAt = 100;

    auto audio = render (engine, 2000, options);

    CHECK (std::abs (audio.left[999]) > 0.3f);
    CHECK_NEAR (audio.left[1000], 0.0f);
}

void testBlockOffset (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (1.0f);
    engine.setRepeatEnabled (true);

    auto a = loadSample (makeWav (dir, "offset.wav", 48000.0, 64, 0.2f));
    engine.setPlaylist (0, makeSnapshot ({ itemFor (a) }));

    RenderOptions options;
    options.noteOnAt = 37;

    auto audio = render (engine, 128, options);

    for (int i = 0; i < 37; ++i)
        CHECK_NEAR (audio.left[(size_t) i], 0.0f);

    CHECK_NEAR (audio.left[37], 0.2f);
    CHECK_NEAR (audio.left[63 + 37 - 1], 0.2f);
}

void testSourceSampleRateDuration (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (1.0f);
    engine.setRepeatEnabled (true);

    auto a = loadSample (makeWav (dir, "sr24k.wav", 24000.0, 100, 0.2f));
    engine.setPlaylist (0, makeSnapshot ({ itemFor (a) }));

    auto audio = render (engine, 400, {});

    CHECK (std::abs (audio.left[199]) > 0.1f);
    CHECK_NEAR (audio.left[200], 0.0f);
}

void testStereoPreservedAndSwap (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (1.0f);
    engine.setRepeatEnabled (false);

    auto stereo = loadSample (makeWav (dir, "stereo.wav", 48000.0, 64, 0.2f, 2));
    CHECK (stereo != nullptr);

    if (stereo == nullptr)
        return;

    CHECK (stereo->isStereo());

    auto item = itemFor (stereo);
    engine.setPlaylist (0, makeSnapshot ({ item }));
    auto neutral = render (engine, 64, {});
    CHECK_NEAR (neutral.left[0], 0.2f);
    CHECK_NEAR (neutral.right[0], -0.2f);

    engine.reset();
    auto swapped = item;
    swapped.swapChannels = true;
    engine.setPlaylist (0, makeSnapshot ({ swapped }));
    auto swap = render (engine, 64, {});
    CHECK_NEAR (swap.left[0], -0.2f);
    CHECK_NEAR (swap.right[0], 0.2f);
}

void testLegacyMono (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (1.0f);
    engine.setRepeatEnabled (false);

    auto stereo = loadSample (makeWav (dir, "legacy_stereo.wav", 48000.0, 64, 0.2f, 2));
    auto item = itemFor (stereo);
    item.legacyMono = true;

    engine.setPlaylist (0, makeSnapshot ({ item }));
    auto audio = render (engine, 64, {});

    CHECK_NEAR (audio.left[0], 0.2f);
    CHECK_NEAR (audio.right[0], 0.2f);
}

void testInvertPanLevel (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (1.0f);
    engine.setRepeatEnabled (false);

    auto stereo = loadSample (makeWav (dir, "stereo_mix.wav", 48000.0, 32, 0.2f, 2));

    auto inverted = itemFor (stereo);
    inverted.invert = true;
    engine.setPlaylist (0, makeSnapshot ({ inverted }));
    auto invert = render (engine, 32, {});
    CHECK_NEAR (invert.left[0], -0.2f);
    CHECK_NEAR (invert.right[0], 0.2f);

    engine.reset();
    auto panned = itemFor (stereo);
    panned.panLeft = 1.0f;
    panned.panRight = 0.0f;
    engine.setPlaylist (0, makeSnapshot ({ panned }));
    auto pan = render (engine, 32, {});
    CHECK_NEAR (pan.left[0], 0.2f);
    CHECK_NEAR (pan.right[0], 0.0f);

    engine.reset();
    auto quiet = itemFor (stereo);
    quiet.gainLinear = 0.5f;
    engine.setPlaylist (0, makeSnapshot ({ quiet }));
    auto level = render (engine, 32, {});
    CHECK_NEAR (level.left[0], 0.1f);
    CHECK_NEAR (level.right[0], -0.1f);
}

void testTunePitch (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (1.0f);
    engine.setRepeatEnabled (false);

    auto a = loadSample (makeWav (dir, "tune.wav", 48000.0, 100, 0.2f));

    auto up = itemFor (a);
    up.tuneSemitones = 12.0f;
    up.pitchRatio = 2.0f;
    engine.setPlaylist (0, makeSnapshot ({ up }));
    auto octaveUp = render (engine, 120, {});
    CHECK_NEAR (octaveUp.left[49], 0.2f);
    CHECK_NEAR (octaveUp.left[50], 0.0f);

    engine.reset();
    auto down = itemFor (a);
    down.tuneSemitones = -12.0f;
    down.pitchRatio = 0.5f;
    engine.setPlaylist (0, makeSnapshot ({ down }));
    auto octaveDown = render (engine, 240, {});
    CHECK_NEAR (octaveDown.left[199], 0.2f);
    CHECK_NEAR (octaveDown.left[200], 0.0f);
}

void testReverse (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (1.0f);
    engine.setRepeatEnabled (false);

    auto ramp = loadSample (makeRampWav (dir, "ramp.wav", 100));
    auto reversed = itemFor (ramp);
    reversed.reverse = true;
    engine.setPlaylist (0, makeSnapshot ({ reversed }));
    auto audio = render (engine, 100, {});
    CHECK_NEAR (audio.left[0], 0.3f, 1.0e-3f);
    CHECK_NEAR (audio.left[99], 0.1f, 1.0e-3f);
}

void testTrim (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (1.0f);
    engine.setRepeatEnabled (false);

    auto a = loadSample (makeWav (dir, "trim.wav", 48000.0, 100, 0.2f));
    auto trimmed = itemFor (a);
    trimmed.trimStart = 0.25;
    trimmed.trimEnd = 0.5;
    engine.setPlaylist (0, makeSnapshot ({ trimmed }));

    auto audio = render (engine, 100, {});
    CHECK_NEAR (audio.left[24], 0.2f);
    CHECK_NEAR (audio.left[25], 0.0f);
}

void testEditAppliesOnNextTrigger (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (8.0f);
    engine.setRepeatEnabled (true);

    auto a = loadSample (makeWav (dir, "next_a.wav", 48000.0, 100, 0.2f));
    auto b = loadSample (makeWav (dir, "next_b.wav", 48000.0, 100, 0.4f));

    engine.setPlaylist (0, makeSnapshot ({ itemFor (a) }));
    auto first = render (engine, 100, {});
    CHECK_NEAR (first.left[0], 0.2f);

    // Replace the playlist while the first voice is still alive: the running
    // voice must keep its copied settings, the next hit must use the new item.
    engine.setPlaylist (0, makeSnapshot ({ itemFor (b) }));
    RenderOptions continueOptions;
    continueOptions.noteOnAt = -1;
    auto rest = render (engine, 6300, continueOptions);

    CHECK_NEAR (rest.left[5899], 0.0f);   // global sample 5999, first tail already done
    CHECK_NEAR (rest.left[5900], 0.4f);   // global 6000: next repeat hit
}

void testEngineStackFootprint()
{
    // The measured Disperser banks live on the heap. This test also exercises
    // the seven-Engine pattern used by the routing test under a 1 MiB stack.
    CHECK (sizeof (Engine) <= 64 * 1024);
    CHECK (sizeof (ShooterAudioProcessor) <= 128 * 1024);
    std::array<Engine, 7> stackBank;
    (void) stackBank;
}

void testHeldPreview (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (8.0f);
    auto sample = loadSample (makeWav (dir, "held_preview.wav", 48000.0, 64, 0.2f));
    engine.setPlaylist (0, makeSnapshot ({ itemFor (sample) }));
    RenderOptions noMidi;
    noMidi.noteOnAt = -1;
    engine.setPreviewHeld (true);
    const auto held = render (engine, 6001, noMidi);
    CHECK_NEAR (held.left[0], 0.2f);
    CHECK_NEAR (held.left[5999], 0.0f);
    CHECK_NEAR (held.left[6000], 0.2f);
    engine.setPreviewHeld (false);
    const auto released = render (engine, 6500, noMidi);
    CHECK_NEAR (released.left[0], 0.2f); // Existing tail is not cut.
    CHECK_NEAR (released.left[5999], 0.0f);
    engine.setPreviewHeld (true);
    CHECK_NEAR (render (engine, 1, noMidi).left[0], 0.2f);
    engine.reset();
    CHECK_NEAR (render (engine, 6500, noMidi).left[6000], 0.0f);
    engine.setRepeatEnabled (false);
    engine.setPreviewHeld (true);
    const auto single = render (engine, 6001, noMidi);
    CHECK_NEAR (single.left[0], 0.2f);
    CHECK_NEAR (single.left[6000], 0.0f);
    engine.setPreviewHeld (false);
    render (engine, 64, noMidi);
    // Releasing the UI must not release a MIDI note of the same pitch.
    engine.setRepeatEnabled (true);
    engine.setPreviewHeld (true);
    render (engine, 64, {});
    engine.setPreviewHeld (false);
    CHECK_NEAR (render (engine, 6001, noMidi).left[5936], 0.2f);
}

void testStoreEditLeavesRunningVoiceUntouched (const juce::File& dir)
{
    ShooterAudioProcessor processor;
    processor.prepareToPlay (48000.0, 512);

    auto file = makeWav (dir, "running_voice.wav", 48000.0, 1000, 0.2f);
    processor.getStore().addFiles (0, juce::StringArray { file.getFullPathName() });

    std::vector<float> output;
    auto renderBlock = [&] (juce::MidiBuffer midi)
    {
        juce::AudioBuffer<float> buffer (2, 512);
        buffer.clear();
        processor.processBlock (buffer, midi);

        for (int i = 0; i < 512; ++i)
            output.push_back (buffer.getSample (0, i));
    };

    juce::MidiBuffer noteOn;
    noteOn.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    renderBlock (noteOn);

    // Edit while the first voice is still playing. Its copied item must not
    // change; the next 8 Hz repeat hit must use the new level.
    processor.getStore().applyEdit ({ { 0, 0 } }, EditField::Level, -60.0);

    for (int block = 0; block < 12; ++block)
        renderBlock (juce::MidiBuffer {});

    CHECK_NEAR (output[700], 0.2f);
    float repeatPeak = 0.0f;
    int repeatAt = -1;
    for (int i = 5800; i < 6200 && i < (int) output.size(); ++i)
        if (std::abs (output[(size_t) i]) > repeatPeak)
        {
            repeatPeak = std::abs (output[(size_t) i]);
            repeatAt = i;
        }
    CHECK (repeatAt >= 0);
    CHECK (repeatPeak < 0.005f);
    CHECK (repeatPeak > 1.0e-6f);
}

void testSixPlaylistRoundRobin (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRateHz (8.0f);
    engine.setRepeatEnabled (true);
    engine.setNumActivePlaylists (6);

    std::vector<SamplePtr> samples;

    for (int i = 0; i < 6; ++i)
        samples.push_back (loadSample (makeWav (dir, "six_" + juce::String (i) + ".wav",
                                                 48000.0, 64, 0.01f * (float) (i + 1))));

    for (int i = 0; i < 6; ++i)
        engine.setPlaylist (i, makeSnapshot ({ itemFor (samples[(size_t) i]) }));

    auto audio = render (engine, 64, {});
    CHECK_NEAR (audio.left[0], 0.21f);

    for (int i = 0; i < 6; ++i)
        CHECK (engine.getPlayhead (i) == 1u);
}

void testSelectionModel()
{
    SelectionModel model;
    model.setLaneRowCounts ({ 3, 2, 1 });

    model.click ({ 0, 1 }, false, false);
    CHECK (model.getCount() == 1);
    CHECK (model.contains ({ 0, 1 }));

    // Shift range inside one lane.
    model.click ({ 0, 2 }, false, true);
    CHECK (model.getCount() == 2);
    CHECK (model.contains ({ 0, 1 }));
    CHECK (model.contains ({ 0, 2 }));

    // Shift range across lanes: anchor 0/1 to 1/0 includes 0/1, 0/2 and 1/0.
    model.click ({ 1, 0 }, false, true);
    CHECK (model.getCount() == 3);
    CHECK (model.contains ({ 0, 1 }));
    CHECK (model.contains ({ 0, 2 }));
    CHECK (model.contains ({ 1, 0 }));

    // Ctrl toggles individual entries without clearing the rest.
    model.click ({ 1, 1 }, true, false);
    CHECK (model.getCount() == 4);
    model.click ({ 1, 1 }, true, false);
    CHECK (model.getCount() == 3);

    // Plain click replaces the selection.
    model.click ({ 2, 0 }, false, false);
    CHECK (model.getCount() == 1);
    CHECK (model.contains ({ 2, 0 }));

    // Invalid target clears.
    model.click ({ 9, 0 }, false, false);
    CHECK (model.getCount() == 0);

    // Shrinking a lane drops refs that no longer exist.
    model.setLaneRowCounts ({ 3, 2, 1 });
    model.click ({ 2, 0 }, false, false);
    model.setLaneRowCounts ({ 3, 2, 0 });
    CHECK (model.getCount() == 0);

    // Mixed-value aggregation.
    std::vector<EntryRef> refs { { 0, 0 }, { 0, 1 } };
    const float values[] = { 0.0f, 0.0f };
    auto same = aggregateValue<float> (refs, [&] (EntryRef r) { return values[(size_t) r.row]; });
    CHECK (! same.mixed);
    CHECK (same.hasValue);

    const float differing[] = { 0.0f, 1.0f };
    auto mixed = aggregateValue<float> (refs, [&] (EntryRef r) { return differing[(size_t) r.row]; });
    CHECK (mixed.mixed);
    CHECK (! mixed.hasValue);
}

void testCustomPlaylistLimitsAndRename()
{
    Engine engine;
    PlaylistStore store (engine);

    CHECK (store.getNumPlaylists() == 4);
    CHECK (store.getPlaylistName (0) == "Transient");
    CHECK (! store.isCustomPlaylist (0));

    // Built-in lanes can be renamed; their routing lane id is immutable.
    const auto baseLaneId = store.getLaneId (0);
    CHECK (store.renamePlaylist (0, "Impact"));
    CHECK (store.getPlaylistName (0) == "Impact");
    CHECK (store.getLaneId (0) == baseLaneId);
    CHECK (! store.isCustomPlaylist (0));

    // Duplicate, empty and over-long names are rejected without changing the kit.
    CHECK (! store.renamePlaylist (1, "Impact"));
    CHECK (store.getPlaylistName (1) == "Kick");
    CHECK (! store.renamePlaylist (1, "   "));
    CHECK (! store.renamePlaylist (1, juce::String::repeatedString ("x", PlaylistStore::maxPlaylistNameLength + 1)));
    CHECK (store.getPlaylistName (1) == "Kick");

    // Creating a custom playlist with an existing name is rejected too.
    CHECK (store.addCustomPlaylist ("impact") == -1);
    CHECK (store.getNumPlaylists() == 4);

    const auto duplicateCreate = store.addCustomPlaylistChecked ("Impact");
    CHECK (! duplicateCreate.ok && duplicateCreate.error == PlaylistEditError::duplicateName);
    CHECK (PlaylistEditResult::describe (duplicateCreate.error).contains ("already exists"));
    const auto emptyCreate = store.addCustomPlaylistChecked ("   ");
    CHECK (emptyCreate.error == PlaylistEditError::emptyName);
    const auto duplicateRename = store.renamePlaylistChecked (1, "Impact");
    CHECK (duplicateRename.error == PlaylistEditError::duplicateName);
    CHECK (store.getPlaylistName (1) == "Kick");
    const auto emptyRename = store.renamePlaylistChecked (1, "   ");
    CHECK (emptyRename.error == PlaylistEditError::emptyName);
    const auto longRename = store.renamePlaylistChecked (
        1, juce::String::repeatedString ("x", PlaylistStore::maxPlaylistNameLength + 1));
    CHECK (longRename.error == PlaylistEditError::nameTooLong);
    const auto invalidRename = store.renamePlaylistChecked (99, "Ghost");
    CHECK (invalidRename.error == PlaylistEditError::invalidPlaylist);
    CHECK (PlaylistEditResult::errorCode (invalidRename.error) == "invalid-playlist");

    for (int i = 0; i < 12; ++i)
        CHECK (store.addCustomPlaylist ("Custom " + juce::String (i + 1)) == 4 + i);

    CHECK (store.getNumPlaylists() == 16);
    CHECK (store.addCustomPlaylist ("Overflow") == -1);
    CHECK (engine.getNumActivePlaylists() == 16);

    const auto limitResult = store.addCustomPlaylistChecked ("Extra");
    CHECK (! limitResult.ok && limitResult.error == PlaylistEditError::limitReached);
    CHECK (PlaylistEditResult::describe (limitResult.error).contains ("16"));

    const auto customLaneId = store.getLaneId (4);
    CHECK (store.renamePlaylist (4, "Muzzle Flash"));
    CHECK (store.getPlaylistName (4) == "Muzzle Flash");
    CHECK (store.getLaneId (4) == customLaneId);

    // A duplicate custom name is rejected, not suffixed silently.
    CHECK (! store.renamePlaylist (5, "Muzzle Flash"));
    CHECK (store.getPlaylistName (5) == "Custom 2");

    CHECK (! store.removePlaylist (0));
    CHECK (store.removePlaylist (4));
    CHECK (store.getNumPlaylists() == 15);
    CHECK (store.getPlaylistName (4) == "Custom 2"); // shifted custom keeps its data and name
    CHECK (engine.getNumActivePlaylists() == 15);
}

void testStoreEditsSharedFileIndependent (const juce::File& dir)
{
    Engine engine;
    PlaylistStore store (engine);

    auto file = makeWav (dir, "shared.wav", 48000.0, 100, 0.2f, 2);
    store.addFiles (0, juce::StringArray { file.getFullPathName() });
    store.addFiles (0, juce::StringArray { file.getFullPathName() });

    CHECK (store.getNumFiles (0) == 2);

    const auto* first = store.getEntry (0, 0);
    const auto* second = store.getEntry (0, 1);
    CHECK (first != nullptr && second != nullptr);

    if (first == nullptr || second == nullptr)
        return;

    CHECK (first->sample == second->sample); // one decode, two entries

    store.applyEdit ({ { 0, 0 } }, EditField::Tune, 12.0);
    store.applyEdit ({ { 0, 1 } }, EditField::Level, -6.0);

    first = store.getEntry (0, 0);
    second = store.getEntry (0, 1);

    CHECK (first->edit.tuneSemitones == 12.0f);
    CHECK (first->edit.levelDb == 0.0f);
    CHECK (first->item.tuneSemitones == 12.0f);
    CHECK_NEAR (first->item.pitchRatio, 2.0f);
    CHECK (second->edit.tuneSemitones == 0.0f);
    CHECK (second->edit.levelDb == -6.0f);
    CHECK (second->item.gainLinear < 0.51f);

    // Timing is per entry: a batch start edit must not copy the end value.
    store.applyEdit ({ { 0, 0 } }, EditField::TrimEnd, 0.8);
    store.applyEdit ({ { 0, 1 } }, EditField::TrimEnd, 0.6);
    store.applyEdit ({ { 0, 0 }, { 0, 1 } }, EditField::TrimStart, 0.2);

    first = store.getEntry (0, 0);
    second = store.getEntry (0, 1);
    CHECK_NEAR ((float) first->edit.start, 0.2f);
    CHECK_NEAR ((float) second->edit.start, 0.2f);
    CHECK_NEAR ((float) first->edit.end, 0.8f);
    CHECK_NEAR ((float) second->edit.end, 0.6f);

    // Batch edit touches only the named field.
    store.applyEdit ({ { 0, 0 }, { 0, 1 } }, EditField::Pan, -1.0);

    first = store.getEntry (0, 0);
    second = store.getEntry (0, 1);
    CHECK (first->edit.tuneSemitones == 12.0f);
    CHECK (second->edit.levelDb == -6.0f);
    CHECK (first->edit.pan == -1.0f);
    CHECK (second->edit.pan == -1.0f);
    CHECK (first->item.panRight == 0.0f);

    // Trim clamps per entry and never crosses over.
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, 0.9);
    first = store.getEntry (0, 0);
    CHECK (first->edit.start < first->edit.end);
    CHECK (first->edit.start > first->edit.end - 0.02);
}

void testPlaylistPersistence (const juce::File& dir)
{
    auto stereo = makeWav (dir, "persist_stereo.wav", 48000.0, 200, 0.2f, 2);
    CHECK (stereo.existsAsFile());

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    store.addFiles (0, juce::StringArray { stereo.getFullPathName() });
    store.addCustomPlaylist ("Muzzle");
    store.addCustomPlaylist ("Shell");
    store.addFiles (4, juce::StringArray { stereo.getFullPathName() });

    const auto missingPath = dir.getChildFile ("persist_missing.wav").getFullPathName();
    store.addFiles (3, juce::StringArray { missingPath });

    store.applyEdit ({ { 0, 0 } }, EditField::Tune, 7.0);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, 0.1);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimEnd, 0.9);
    store.applyEdit ({ { 0, 0 } }, EditField::Pan, -0.5);
    store.applyEdit ({ { 0, 0 } }, EditField::Level, -3.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Reverse, 1.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Invert, 1.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Swap, 1.0);
    store.applyEdit ({ { 4, 0 } }, EditField::Level, -6.0);
    store.renamePlaylist (5, "Shells");

    auto& state = processor.getValueTreeState();
    auto* rate = state.getParameter (ShooterAudioProcessor::rateId);
    rate->setValueNotifyingHost (rate->convertTo0to1 (12.5f));
    auto* hold = state.getParameter (ShooterAudioProcessor::holdRepeatId);
    hold->setValueNotifyingHost (0.0f);

    juce::MemoryBlock block;
    processor.getStateInformation (block);

    auto stateXml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
    CHECK (stateXml != nullptr);
    const auto xmlText = stateXml != nullptr ? stateXml->toString() : juce::String();
    CHECK (xmlText.contains ("version=\"3\""));
    CHECK (xmlText.contains ("Muzzle"));
    CHECK (xmlText.contains ("Shells"));

    ShooterAudioProcessor restored;
    restored.setStateInformation (block.getData(), (int) block.getSize());
    auto& restoredStore = restored.getStore();

    CHECK (restoredStore.getNumPlaylists() == 6);
    CHECK (restoredStore.getPlaylistName (0) == "Transient");
    CHECK (restoredStore.getPlaylistName (4) == "Muzzle");
    CHECK (restoredStore.getPlaylistName (5) == "Shells");
    CHECK (restoredStore.getMissingCount (3) == 1);

    const auto* entry = restoredStore.getEntry (0, 0);
    CHECK (entry != nullptr);

    if (entry != nullptr)
    {
        CHECK_NEAR (entry->edit.tuneSemitones, 7.0f);
        CHECK_NEAR ((float) entry->edit.start, 0.1f);
        CHECK_NEAR ((float) entry->edit.end, 0.9f);
        CHECK_NEAR (entry->edit.pan, -0.5f);
        CHECK_NEAR (entry->edit.levelDb, -3.0f);
        CHECK (entry->edit.reverse);
        CHECK (entry->edit.invert);
        CHECK (entry->edit.swapChannels);
        CHECK (! entry->legacyMono);
        CHECK (entry->sample != nullptr && entry->sample->isStereo());
    }

    const auto* custom = restoredStore.getEntry (4, 0);
    CHECK (custom != nullptr);

    if (custom != nullptr)
    {
        CHECK_NEAR (custom->edit.levelDb, -6.0f);
        CHECK_NEAR (custom->edit.tuneSemitones, 0.0f);
    }

    const auto restoredRate = restored.getValueTreeState().getRawParameterValue (ShooterAudioProcessor::rateId)->load();
    const auto restoredHold = restored.getValueTreeState().getRawParameterValue (ShooterAudioProcessor::holdRepeatId)->load();
    CHECK (std::abs (restoredRate - 12.5f) < 0.01f);
    CHECK (restoredHold < 0.5f);

    restored.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 128);
    buffer.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    restored.processBlock (buffer, midi);
    CHECK (buffer.getMagnitude (0, 0, 128) > 0.0f);
}

void testPlaylistRenamePreservesRoutingAndRoundtrip (const juce::File& dir)
{
    auto hit = makeWav (dir, "rename_hit.wav", 48000.0, 4800, 0.3f, 2);
    auto tail = makeWav (dir, "rename_tail.wav", 48000.0, 4800, 0.1f, 1);
    CHECK (hit.existsAsFile() && tail.existsAsFile());

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    CHECK (store.addCustomPlaylist ("Muzzle") == 4);
    store.addFiles (0, juce::StringArray { hit.getFullPathName() });
    store.addFiles (4, juce::StringArray { tail.getFullPathName() });
    store.applyEdit ({ { 0, 0 } }, EditField::Tune, 4.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Level, -6.0);
    store.setPlaylistVolume (0, -3.0f);
    store.setPlaylistPan (0, 0.35f);
    store.setPlaylistOffsetMs (0, 100.0);
    store.setPlaylistOffsetMs (4, 1500.0);
    CHECK (store.addFxSlot (0, EffectType::saturation));
    CHECK (store.addFxSlot (4, EffectType::comp3));

    const auto* slot = store.getFxSlot (0, 0);
    CHECK (slot != nullptr);

    if (slot != nullptr)
        CHECK (store.setFxParam (0, slot->id, 0, 30.0f));

    const auto baseLaneId = store.getLaneId (0);
    const auto customLaneId = store.getLaneId (4);

    CHECK (store.renamePlaylist (0, "Impact"));
    CHECK (store.renamePlaylist (1, "Transient")); // the old base name is now free
    CHECK (store.renamePlaylist (4, "Muzzle Flash"));
    CHECK (store.getLaneId (0) == baseLaneId);
    CHECK (store.getLaneId (4) == customLaneId);
    CHECK (! store.isCustomPlaylist (0));
    CHECK (store.isCustomPlaylist (4));
    CHECK (store.getNumFiles (0) == 1);
    CHECK (store.getNumFiles (4) == 1);
    CHECK (store.getNumFxSlots (0) == 1);
    CHECK (store.getNumFxSlots (4) == 1);
    CHECK_NEAR (store.getPlaylistVolumeDb (0), -3.0f);
    CHECK_NEAR (store.getPlaylistPan (0), 0.35f);
    CHECK_NEAR (store.getPlaylistOffsetMs (0), 100.0);
    CHECK_NEAR (store.getPlaylistOffsetMs (4), 1500.0);

    auto* hold = processor.getValueTreeState().getParameter (ShooterAudioProcessor::holdRepeatId);
    CHECK (hold != nullptr);

    if (hold != nullptr)
        hold->setValueNotifyingHost (0.0f); // isolate the launch offsets

    juce::MemoryBlock block;
    processor.getStateInformation (block);

    ShooterAudioProcessor restored;
    restored.setStateInformation (block.getData(), (int) block.getSize());
    auto& restoredStore = restored.getStore();

    CHECK (restoredStore.getNumPlaylists() == 5);
    CHECK (restoredStore.getPlaylistName (0) == "Impact");
    CHECK (restoredStore.getPlaylistName (1) == "Transient");
    CHECK (restoredStore.getPlaylistName (4) == "Muzzle Flash");
    CHECK (restoredStore.getLaneId (0) == baseLaneId);
    CHECK (restoredStore.getLaneId (4) == customLaneId);
    CHECK (restoredStore.getNumFiles (0) == 1);
    CHECK (restoredStore.getNumFiles (4) == 1);
    CHECK (restoredStore.getNumFxSlots (0) == 1);
    CHECK (restoredStore.getNumFxSlots (4) == 1);
    CHECK_NEAR (restoredStore.getPlaylistVolumeDb (0), -3.0f);
    CHECK_NEAR (restoredStore.getPlaylistPan (0), 0.35f);
    CHECK_NEAR (restoredStore.getPlaylistOffsetMs (0), 100.0);
    CHECK_NEAR (restoredStore.getPlaylistOffsetMs (4), 1500.0);

    const auto* restoredEntry = restoredStore.getEntry (0, 0);
    CHECK (restoredEntry != nullptr);

    if (restoredEntry != nullptr)
    {
        CHECK_NEAR (restoredEntry->edit.tuneSemitones, 4.0f);
        CHECK_NEAR (restoredEntry->edit.levelDb, -6.0f);
        CHECK (restoredEntry->sample != nullptr);
        CHECK (restoredEntry->sample->path == hit.getFullPathName());
    }

    // A MIDI note on the restored project still reaches both renamed lanes.
    restored.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    buffer.clear();
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    restored.processBlock (buffer, midi);
    CHECK (restored.getEngine().getPlayhead (baseLaneId) == 1u);
    CHECK (restored.getEngine().getPlayhead (customLaneId) == 1u);

    // Both renamed lanes have a 100 ms or longer launch delay, so the first
    // block is silent; the base lane must sound before the 1500 ms custom lane.
    CHECK (buffer.getMagnitude (0, 0, 512) == 0.0f);

    juce::AudioBuffer<float> later (2, 512);
    float heard = 0.0f;
    juce::MidiBuffer none;
    for (int block = 0; block < 11; ++block)
    {
        later.clear();
        restored.processBlock (later, none);
        heard = juce::jmax (heard, later.getMagnitude (0, 0, 512));
    }
    CHECK (heard > 0.0f); // 100 ms = 4800 samples, at least one block past the first

    // The same renamed kit survives a preset save/load in a fresh instance.
    const auto presetRoot = dir.getChildFile ("RenamePresets");
    PresetLibrary library (presetRoot);
    const auto saved = library.save ("User", "Renamed Kit", processor.createPresetState());
    CHECK (saved.wasOk());
    const auto presets = library.scan();
    CHECK (presets.size() == 1);

    if (! presets.isEmpty())
    {
        ShooterAudioProcessor presetRestored;
        presetRestored.getPresetLibrary().setRootDirectory (presetRoot);
        CHECK (presetRestored.loadPreset (presets[0].file).wasOk());
        auto& presetStore = presetRestored.getStore();

        CHECK (presetStore.getNumPlaylists() == 5);
        CHECK (presetStore.getPlaylistName (0) == "Impact");
        CHECK (presetStore.getPlaylistName (1) == "Transient");
        CHECK (presetStore.getPlaylistName (4) == "Muzzle Flash");
        CHECK (presetStore.getLaneId (0) == baseLaneId);
        CHECK (presetStore.getLaneId (4) == customLaneId);
        CHECK (presetStore.getNumFiles (0) == 1);
        CHECK (presetStore.getNumFxSlots (0) == 1);
        CHECK (presetStore.getNumFxSlots (4) == 1);
        CHECK_NEAR (presetStore.getPlaylistOffsetMs (4), 1500.0);

        presetRestored.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> presetBuffer (2, 512);
        presetBuffer.clear();
        juce::MidiBuffer presetMidi;
        presetMidi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        presetRestored.processBlock (presetBuffer, presetMidi);
        CHECK (presetRestored.getEngine().getPlayhead (baseLaneId) == 1u);
        CHECK (presetRestored.getEngine().getPlayhead (customLaneId) == 1u);
    }
}

// Generated by the actual v0.1 processor (v0.1 build) and pasted verbatim.
// The path token is replaced with the test fixture directory at run time.
const char* const v1FixtureXml = R"(<?xml version="1.0" encoding="UTF-8"?>

<shooterKit schema="1">
  <PARAM id="gainDb" value="0.0"/>
  <PARAM id="holdRepeat" value="0.0"/>
  <PARAM id="repeatRate" value="12.5"/>
  <PLAYLISTS version="1">
    <PLAYLIST index="0">
      <FILE path="/__SHOOTER_V1_FIXTURE__/FIXTURE.wav"/>
    </PLAYLIST>
    <PLAYLIST index="1"/>
    <PLAYLIST index="2"/>
    <PLAYLIST index="3">
      <FILE path="/__SHOOTER_V1_FIXTURE__/MISSING.wav"/>
    </PLAYLIST>
  </PLAYLISTS>
</shooterKit>
)";

juce::MemoryBlock makeV1StateBlock (const juce::File& dir)
{
    juce::String xml (v1FixtureXml);
    xml = xml.replace ("/__SHOOTER_V1_FIXTURE__", dir.getFullPathName());

    auto element = juce::parseXML (xml);
    juce::MemoryBlock block;

    if (element != nullptr)
        juce::AudioProcessor::copyXmlToBinary (*element, block);

    return block;
}

void testV1FixtureMigration (const juce::File& dir)
{
    // v0.1 decoded channel 0 only; this stereo fixture lets us prove that the
    // migrated entry keeps left-only playback until L/R is explicitly used.
    auto file = makeWav (dir, "FIXTURE.wav", 48000.0, 128, 0.3f, 2);
    CHECK (file.existsAsFile());

    auto block = makeV1StateBlock (dir);
    CHECK (block.getSize() > 0);

    ShooterAudioProcessor processor;
    processor.setStateInformation (block.getData(), (int) block.getSize());

    auto& store = processor.getStore();
    CHECK (store.getNumPlaylists() == 4);
    CHECK (store.getPlaylistName (0) == "Transient");
    CHECK (store.getPlaylistName (3) == "Tail");
    CHECK (store.getNumFiles (0) == 1);
    CHECK (store.getNumFiles (1) == 0);
    CHECK (store.getNumFiles (3) == 1);
    CHECK (store.getMissingCount (0) == 0);
    CHECK (store.getMissingCount (3) == 1);

    const auto* entry = store.getEntry (0, 0);
    CHECK (entry != nullptr);

    if (entry != nullptr)
    {
        CHECK (entry->sample != nullptr);
        CHECK (entry->sample->isStereo());
        CHECK (entry->legacyMono);
        CHECK_NEAR ((float) entry->edit.start, 0.0f);
        CHECK_NEAR ((float) entry->edit.end, 1.0f);
        CHECK_NEAR (entry->edit.tuneSemitones, 0.0f);
        CHECK_NEAR (entry->edit.pan, 0.0f);
        CHECK_NEAR (entry->edit.levelDb, 0.0f);
        CHECK (! entry->edit.reverse);
        CHECK (! entry->edit.invert);
        CHECK (! entry->edit.swapChannels);
    }

    CHECK (std::abs (processor.getValueTreeState().getRawParameterValue (ShooterAudioProcessor::rateId)->load() - 12.5f) < 0.01f);

    processor.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 128);
    buffer.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    processor.processBlock (buffer, midi);

    // v0.1 left-only migration: both outputs carry channel 0 (+0.3), not ch1 (-0.3).
    CHECK_NEAR (buffer.getSample (0, 0), 0.3f);
    CHECK_NEAR (buffer.getSample (1, 0), 0.3f);

    // Re-save migrates to schema 2 while keeping neutral settings.
    juce::MemoryBlock resaved;
    processor.getStateInformation (resaved);
    auto xml = juce::AudioProcessor::getXmlFromBinary (resaved.getData(), (int) resaved.getSize());
    CHECK (xml != nullptr);

    if (xml != nullptr)
    {
        CHECK (xml->toString().contains ("version=\"3\""));
        CHECK (xml->toString().contains ("legacyMono=\"1\""));
        CHECK (xml->toString().contains ("start=\"0.0\""));
    }
}

void testV1SwapPromotesToStereo (const juce::File& dir)
{
    auto file = makeWav (dir, "FIXTURE.wav", 48000.0, 64, 0.3f, 2);
    juce::ignoreUnused (file);
    auto block = makeV1StateBlock (dir);

    ShooterAudioProcessor processor;
    processor.setStateInformation (block.getData(), (int) block.getSize());
    auto& store = processor.getStore();

    store.applyEdit ({ { 0, 0 } }, EditField::Swap, 1.0);

    const auto* entry = store.getEntry (0, 0);
    CHECK (entry != nullptr);

    if (entry == nullptr)
        return;

    CHECK (! entry->legacyMono);
    CHECK (entry->edit.swapChannels);

    processor.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 64);
    buffer.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    processor.processBlock (buffer, midi);

    // Native stereo, swapped: L gets ch1 (-0.3), R gets ch0 (+0.3).
    CHECK_NEAR (buffer.getSample (0, 0), -0.3f);
    CHECK_NEAR (buffer.getSample (1, 0), 0.3f);
}

std::array<float, maxEffectParams> neutralParams (EffectType type)
{
    std::array<float, maxEffectParams> params {};
    const auto& d = getEffectDescriptor (type);

    for (int i = 0; i < d.numParams; ++i)
        params[(size_t) i] = d.params[(size_t) i].defaultValue;

    switch (type)
    {
        case EffectType::transientShaper: params[0] = 0.0f; params[1] = 0.0f; break;
        case EffectType::disperser: params[0] = 0.0f; break;
        case EffectType::eq3: params[0] = 0.0f; params[2] = 0.0f; params[4] = 0.0f; break;
        case EffectType::comp3: params[0] = 0.0f; break;
        case EffectType::saturation: params[0] = 0.0f; break;
        case EffectType::none: break;
    }

    return params;
}

std::array<float, maxEffectParams> extremeParams (EffectType type)
{
    std::array<float, maxEffectParams> params {};
    const auto& d = getEffectDescriptor (type);

    for (int i = 0; i < d.numParams; ++i)
        params[(size_t) i] = d.params[(size_t) i].maxValue;

    if (type == EffectType::transientShaper)
        params[1] = 100.0f;
    if (type == EffectType::disperser)
        params[2] = 100.0f;

    return params;
}

void testEffectNeutralAndSafety()
{
    const EffectType types[] = { EffectType::transientShaper, EffectType::disperser,
                                 EffectType::eq3, EffectType::comp3, EffectType::saturation };

    juce::AudioBuffer<float> original (2, 512);

    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 512; ++i)
            original.setSample (ch, i, 0.2f * std::sin (0.03f * (float) i + (float) ch));

    for (auto type : types)
    {
        juce::AudioBuffer<float> buffer (original);
        EffectState state;
        prepareEffect (state, 48000.0);
        processEffect (state, type, neutralParams (type), buffer, 512);

        float maximum = 0.0f;

        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                maximum = juce::jmax (maximum, std::abs (buffer.getSample (ch, i)
                                                        - original.getSample (ch, i)));

        CHECK (maximum < 1.0e-6f);
        CHECK (getEffectDescriptor (type).numParams > 0);
    }

    // Non-finite input and extreme settings must not poison the state or output.
    for (auto type : types)
    {
        juce::AudioBuffer<float> buffer (2, 512);

        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                buffer.setSample (ch, i, 0.3f * std::sin (0.01f * (float) i));

        buffer.setSample (0, 10, std::numeric_limits<float>::quiet_NaN());
        buffer.setSample (1, 20, std::numeric_limits<float>::infinity());

        EffectState state;
        prepareEffect (state, 48000.0);

        for (int block = 0; block < 3; ++block)
            processEffect (state, type, extremeParams (type), buffer, 512);

        bool finite = true;

        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
            {
                const auto value = buffer.getSample (ch, i);
                finite = finite && std::isfinite (value) && std::abs (value) <= 8.0f;
            }

        CHECK (finite);
    }

    CHECK (getEffectDescriptor (EffectType::transientShaper).numParams == 3);
    CHECK (getEffectDescriptor (EffectType::eq3).numParams == 6);
    CHECK (effectTypeFromId ("comp3") == EffectType::comp3);
    CHECK (effectTypeFromId ("nope") == EffectType::none);
    CHECK_NEAR (clampEffectParam (EffectType::saturation, 0, 999.0f), 36.0f);
    CHECK_NEAR (clampEffectParam (EffectType::eq3, 1, -50.0f), 40.0f);
}

void testLaneRoutingAndChain (const juce::File& dir)
{
    auto a = loadSample (makeWav (dir, "route_a.wav", 48000.0, 6000, 0.25f, 2));
    auto b = loadSample (makeWav (dir, "route_b.wav", 48000.0, 6000, 0.10f, 2));
    CHECK (a != nullptr && b != nullptr);

    if (a == nullptr || b == nullptr)
        return;

    auto setup = [&] (Engine& engine)
    {
        engine.prepare (48000.0, 512);
        engine.setRepeatEnabled (false);
        engine.setRateHz (1.0f);
        engine.setPlaylist (0, makeSnapshot ({ itemFor (a) }));
        engine.setPlaylist (1, makeSnapshot ({ itemFor (b) }));
    };

    Engine dry;
    setup (dry);
    auto neutral = render (dry, 256, {});
    CHECK_NEAR (neutral.left[0], 0.35f);
    CHECK_NEAR (neutral.right[0], -0.35f);

    // Lane volume is a post-FX mixer control; -6 dB attenuates only that lane.
    Engine mixed;
    setup (mixed);
    mixed.setLaneMix (0, -6.0f, 0.0f);
    auto quieter = render (mixed, 4800, {});
    CHECK_NEAR (quieter.left[4799], 0.10f + 0.25f * 0.501187f);

    // A chain on lane 0 must not alter lane 1.
    Engine chained;
    setup (chained);

    FxChainSnapshot chain;
    chain.count = 1;
    chain.slots[0].stateIndex = 0;
    chain.slots[0].type = EffectType::saturation;
    chain.slots[0].bypassed = false;
    chain.slots[0].params = extremeParams (EffectType::saturation);
    chained.setLaneChain (0, chain, 0xffu);

    auto saturated = render (chained, 256, {});
    CHECK (saturated.left[0] > 0.5f);
    CHECK (saturated.right[0] < -0.5f);
    CHECK (chained.isLaneChainSlotActive (0, 0));
    CHECK (! chained.isLaneChainSlotActive (1, 0));

    // Chain on lane 0 does not process lane 1's audio: with lane 0 silent, the
    // lane-1 output must be bit-identical to the dry render.
    Engine isolated;
    isolated.prepare (48000.0, 512);
    isolated.setRepeatEnabled (false);
    isolated.setRateHz (1.0f);
    isolated.setPlaylist (1, makeSnapshot ({ itemFor (b) }));
    isolated.setLaneChain (0, chain, 0xffu);
    auto isolatedAudio = render (isolated, 256, {});
    CHECK_NEAR (isolatedAudio.left[0], 0.10f);
    CHECK_NEAR (isolatedAudio.right[0], -0.10f);

    // Bypass is exact: the inserted slot contributes nothing.
    Engine bypassed;
    setup (bypassed);
    chain.slots[0].bypassed = true;
    bypassed.setLaneChain (0, chain, 0xffu);
    auto bypassAudio = render (bypassed, 256, {});
    CHECK_NEAR (bypassAudio.left[0], 0.35f);
    CHECK_NEAR (bypassAudio.right[0], -0.35f);

    // Stable lane ids: a voice triggered on lane 5 stays on lane 5 even when it
    // is the only active lane and the default lanes are silent.
    Engine sparse;
    sparse.prepare (48000.0, 512);
    sparse.setRepeatEnabled (false);
    sparse.setPlaylist (5, makeSnapshot ({ itemFor (b) }));
    int order[] = { 5 };
    sparse.setLaneOrder (order, 1);
    auto sparseAudio = render (sparse, 128, {});
    CHECK_NEAR (sparseAudio.left[0], 0.10f);
    CHECK (sparse.getPlayhead (5) == 1u);
    CHECK (sparse.getPlayhead (0) == 0u);
}

void testLaneRemovalStopsOnlyThatLane (const juce::File& dir)
{
    Engine engine;
    PlaylistStore store (engine);

    auto four = makeWav (dir, "remove_four.wav", 48000.0, 6000, 0.5f);
    auto five = makeWav (dir, "remove_five.wav", 48000.0, 6000, 0.2f);
    CHECK (four.existsAsFile() && five.existsAsFile());

    CHECK (store.addCustomPlaylist ("Four") == 4);
    CHECK (store.addCustomPlaylist ("Five") == 5);
    store.addFiles (4, juce::StringArray { four.getFullPathName() });
    store.addFiles (5, juce::StringArray { five.getFullPathName() });

    // A chain on the lane that will be removed, with real DSP state.
    CHECK (store.addFxSlot (4, EffectType::saturation));
    const auto* slot = store.getFxSlot (4, 0);

    if (slot != nullptr)
    {
        store.setFxParam (4, slot->id, 0, 30.0f);
        store.setFxBypass (4, slot->id, true); // bypassed for the amplitude check
    }

    engine.prepare (48000.0, 512);
    engine.setRepeatEnabled (false);
    engine.setRateHz (1.0f);

    juce::AudioBuffer<float> first (2, 64);
    first.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    engine.process (first, midi);

    CHECK_NEAR (first.getSample (0, 0), 0.7f);

    juce::AudioBuffer<float> tail (2, 64);
    tail.clear();
    engine.process (tail, juce::MidiBuffer {});
    CHECK_NEAR (tail.getSample (0, 0), 0.7f);

    // Remove the custom lane while both voices are still sounding. Only its
    // lane must stop; the next lane keeps its own voice and FX state.
    CHECK (store.removePlaylist (4));
    CHECK (store.getNumPlaylists() == 5);
    CHECK (store.getPlaylistName (4) == "Five");

    juce::AudioBuffer<float> after (2, 64);
    after.clear();
    engine.process (after, juce::MidiBuffer {});

    CHECK_NEAR (after.getSample (0, 0), 0.2f);
    CHECK_NEAR (after.getSample (1, 0), 0.2f);
}

void testEffectBlockPartitionAndSampleRates (const juce::File& dir)
{
    auto sample = loadSample (makeWav (dir, "partition.wav", 48000.0, 4000, 0.2f, 2));

    if (sample == nullptr)
    {
        CHECK (false);
        return;
    }

    auto makeEngine = [&] (Engine& engine, int blockSize)
    {
        engine.prepare (48000.0, 512);
        engine.setRepeatEnabled (false);
        engine.setRateHz (1.0f);
        engine.setPlaylist (0, makeSnapshot ({ itemFor (sample) }));

        FxChainSnapshot chain;
        chain.count = 2;

        chain.slots[0].stateIndex = 0;
        chain.slots[0].type = EffectType::eq3;
        chain.slots[0].params = { 8.0f, 120.0f, -6.0f, 900.0f, 4.0f, 6000.0f };

        chain.slots[1].stateIndex = 1;
        chain.slots[1].type = EffectType::comp3;
        chain.slots[1].params = { 60.0f, 100.0f, 50.0f, 0.0f, 0.0f, 0.0f };

        engine.setLaneChain (0, chain, 0xffu);
    };

    Engine small, large;
    makeEngine (small, 64);
    makeEngine (large, 512);

    RenderOptions smallOptions; smallOptions.blockSize = 64;
    RenderOptions largeOptions; largeOptions.blockSize = 512;

    auto a = render (small, 4000, smallOptions);
    auto b = render (large, 4000, largeOptions);

    float maximum = 0.0f;

    for (size_t i = 0; i < a.left.size() && i < b.left.size(); ++i)
        maximum = juce::jmax (maximum,
                              std::abs (a.left[i] - b.left[i]),
                              std::abs (a.right[i] - b.right[i]));

    CHECK (maximum < 1.0e-5f);

    const double rates[] = { 44100.0, 96000.0 };

    for (auto rate : rates)
    {
        Engine engine;
        engine.prepare (rate, 256);
        engine.setRepeatEnabled (false);
        engine.setPlaylist (0, makeSnapshot ({ itemFor (sample) }));

        FxChainSnapshot chain;
        chain.count = 3;
        chain.slots[0].stateIndex = 0;
        chain.slots[0].type = EffectType::saturation;
        chain.slots[0].params = { 36.0f, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f };
        chain.slots[1].stateIndex = 1;
        chain.slots[1].type = EffectType::disperser;
        chain.slots[1].params = { 100.0f, 8000.0f, 100.0f, 0.0f, 0.0f, 0.0f };
        chain.slots[2].stateIndex = 2;
        chain.slots[2].type = EffectType::transientShaper;
        chain.slots[2].params = { 100.0f, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f };
        engine.setLaneChain (0, chain, 0xffu);

        RenderOptions options; options.blockSize = 256;
        auto audio = render (engine, 2048, options);

        bool finite = true;

        for (size_t i = 0; i < audio.left.size(); ++i)
            finite = finite && std::isfinite (audio.left[i])
                     && std::isfinite (audio.right[i])
                     && std::abs (audio.left[i]) <= 8.0f
                     && std::abs (audio.right[i]) <= 8.0f;

        CHECK (finite);
    }
}

void testRackModelAndState()
{
    ShooterAudioProcessor processor;
    auto& store = processor.getStore();

    CHECK (store.getNumFxSlots (0) == 0);
    CHECK (store.addCustomPlaylist ("Muzzle") == 4);
    CHECK (store.setPlaylistVolume (0, -3.0f));
    CHECK (store.setPlaylistPan (0, -0.5f));
    CHECK_NEAR (store.getPlaylistVolumeDb (0), -3.0f);
    CHECK_NEAR (store.getPlaylistPan (0), -0.5f);

    CHECK (store.addFxSlot (4, EffectType::saturation));
    CHECK (store.addFxSlot (4, EffectType::eq3));
    CHECK (store.getNumFxSlots (4) == 2);

    const auto* first = store.getFxSlot (4, 0);
    CHECK (first != nullptr);

    if (first == nullptr)
        return;

    const auto firstId = first->id;
    CHECK (store.getFxSlotById (4, firstId) != nullptr);
    CHECK (store.setFxParam (4, firstId, 0, 24.0f));
    CHECK_NEAR (store.getFxSlotById (4, firstId)->params[0], 24.0f);
    CHECK (store.setFxBypass (4, firstId, true));
    CHECK (store.getFxSlotById (4, firstId)->bypassed);

    CHECK (store.moveFxSlot (4, firstId, 1));
    CHECK (store.getFxSlot (4, 1) != nullptr);
    CHECK (store.getFxSlot (4, 1)->id == firstId);
    CHECK (store.getFxSlotOrder (4, firstId) == 1);
    CHECK (! store.moveFxSlot (4, firstId, 1));

    CHECK (store.removeFxSlot (4, firstId));
    CHECK (store.getNumFxSlots (4) == 1);
    CHECK (store.getFxSlotById (4, firstId) == nullptr);

    // Independent racks: another lane is still empty.
    CHECK (store.getNumFxSlots (5) == 0);

    juce::MemoryBlock block;
    processor.getStateInformation (block);
    auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
    CHECK (xml != nullptr);

    if (xml == nullptr)
        return;

    const auto text = xml->toString();
    CHECK (text.contains ("version=\"3\""));
    CHECK (text.contains ("FXSLOT"));
    CHECK (text.contains ("volumeDb=\"-3.0\""));

    ShooterAudioProcessor restored;
    restored.setStateInformation (block.getData(), (int) block.getSize());
    auto& restoredStore = restored.getStore();

    CHECK_NEAR (restoredStore.getPlaylistVolumeDb (0), -3.0f);
    CHECK_NEAR (restoredStore.getPlaylistPan (0), -0.5f);
    CHECK (restoredStore.getNumFxSlots (4) == 1);
    CHECK (restoredStore.getNumFxSlots (5) == 0);

    const auto* restoredSlot = restoredStore.getFxSlot (4, 0);
    CHECK (restoredSlot != nullptr);

    if (restoredSlot != nullptr)
        CHECK (restoredSlot->type == EffectType::eq3);

    // Neutral lane mix stays neutral after a round trip.
    CHECK (restoredStore.getPlaylistVolumeDb (1) == 0.0f);
    CHECK (restoredStore.getPlaylistPan (1) == 0.0f);
}

void testPresetLibraryRoundtrip()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("ShooterVST-presets-" + juce::String::toHexString (juce::Time::currentTimeMillis()));
    dir.createDirectory();
    const auto presetRoot = dir.getChildFile ("Library");
    const auto sampleDir = dir.getChildFile ("Samples");
    sampleDir.createDirectory();

    auto hit = makeWav (sampleDir, "hit.wav", 48000.0, 300, 0.3f, 2);
    auto body = makeWav (sampleDir, "body.wav", 48000.0, 400, 0.15f, 1);
    CHECK (hit.existsAsFile() && body.existsAsFile());

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    store.addFiles (0, juce::StringArray { hit.getFullPathName() });
    store.addFiles (1, juce::StringArray { body.getFullPathName() });
    store.addCustomPlaylist ("Muzzle");
    store.addFiles (4, juce::StringArray { hit.getFullPathName() });
    store.addFiles (3, juce::StringArray { sampleDir.getChildFile ("gone.wav").getFullPathName() });

    store.applyEdit ({ { 0, 0 } }, EditField::Tune, 5.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Level, -4.0);
    store.setPlaylistVolume (1, -6.0f);
    store.setPlaylistPan (1, 0.3f);
    CHECK (store.addFxSlot (4, EffectType::transientShaper));
    CHECK (store.addFxSlot (4, EffectType::comp3));

    const auto* slot = store.getFxSlot (4, 0);
    CHECK (slot != nullptr);

    if (slot != nullptr)
        CHECK (store.setFxParam (4, slot->id, 0, 80.0f));

    auto& state = processor.getValueTreeState();
    auto* rate = state.getParameter (ShooterAudioProcessor::rateId);
    rate->setValueNotifyingHost (rate->convertTo0to1 (14.0f));

    PresetLibrary library (presetRoot);
    CHECK (library.save ("User", "Combat Kit", processor.createPresetState()).wasOk());

    auto presets = library.scan();
    CHECK (presets.size() == 1);

    if (presets.isEmpty())
        return;

    CHECK (presets[0].collection == "User");
    CHECK (presets[0].name == "Combat Kit");

    ShooterAudioProcessor restored;
    restored.getPresetLibrary().setRootDirectory (presetRoot);
    CHECK (restored.loadPreset (presets[0].file).wasOk());

    auto& restoredStore = restored.getStore();
    CHECK (restoredStore.getNumPlaylists() == 5);
    CHECK (restoredStore.getPlaylistName (4) == "Muzzle");
    CHECK (restoredStore.getMissingCount (3) == 1);
    CHECK (restoredStore.getNumFxSlots (4) == 2);
    CHECK_NEAR (restoredStore.getPlaylistVolumeDb (1), -6.0f);
    CHECK_NEAR (restoredStore.getPlaylistPan (1), 0.3f);

    const auto* restoredHit = restoredStore.getEntry (0, 0);
    CHECK (restoredHit != nullptr);

    if (restoredHit != nullptr)
    {
        CHECK_NEAR ((float) restoredHit->edit.tuneSemitones, 5.0f);
        CHECK_NEAR ((float) restoredHit->edit.levelDb, -4.0f);
        CHECK (restoredHit->sample != nullptr);
        CHECK (restoredHit->sample->path == hit.getFullPathName());
    }

    CHECK (std::abs (restored.getValueTreeState().getRawParameterValue (ShooterAudioProcessor::rateId)->load() - 14.0f) < 0.05f);

    // Saving the same name again must not overwrite: a numbered copy appears.
    CHECK (library.save ("User", "Combat Kit", processor.createPresetState()).wasOk());
    auto secondScan = library.scan();
    CHECK (secondScan.size() == 2);

    // A corrupt file is rejected and leaves the current kit untouched.
    auto corrupt = presetRoot.getChildFile ("User").getChildFile ("Broken.shkpreset");
    corrupt.replaceWithText ("this is not a preset");
    const auto playlistCountBefore = restoredStore.getNumPlaylists();
    const auto nameBefore = restoredStore.getPlaylistName (4);
    CHECK (restored.loadPreset (corrupt).failed());
    CHECK (restoredStore.getNumPlaylists() == playlistCountBefore);
    CHECK (restoredStore.getPlaylistName (4) == nameBefore);

    // Wrong format version is rejected too.
    auto wrongVersion = presetRoot.getChildFile ("User").getChildFile ("Future.shkpreset");
    wrongVersion.replaceWithText ("<SHOOTERKIT_PRESET version=\"99\"><PLAYLISTS version=\"3\"/></SHOOTERKIT_PRESET>");
    CHECK (restored.loadPreset (wrongVersion).failed());

    library.scan();
    dir.deleteRecursively();
}

void testV2MigrationKeepsAudioAndNeutralMix (const juce::File& dir)
{
    auto a = makeWav (dir, "v2_a.wav", 48000.0, 200, 0.25f, 2);
    auto b = makeWav (dir, "v2_b.wav", 48000.0, 200, 0.10f, 2);
    CHECK (a.existsAsFile() && b.existsAsFile());

    juce::String xml;
    xml << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<shooterKit schema=\"1\">\n"
        << "  <PARAM id=\"gainDb\" value=\"0.0\"/>\n"
        << "  <PARAM id=\"holdRepeat\" value=\"1.0\"/>\n"
        << "  <PARAM id=\"repeatRate\" value=\"8.0\"/>\n"
        << "  <PLAYLISTS version=\"2\" count=\"5\">\n"
        << "    <PLAYLIST index=\"0\" name=\"Transient\" custom=\"0\">\n"
        << "      <FILE path=\"" << a.getFullPathName() << "\"/>\n"
        << "    </PLAYLIST>\n"
        << "    <PLAYLIST index=\"1\" name=\"Kick\" custom=\"0\">\n"
        << "      <FILE path=\"" << b.getFullPathName() << "\"/>\n"
        << "    </PLAYLIST>\n"
        << "    <PLAYLIST index=\"2\" name=\"Mech\" custom=\"0\"/>\n"
        << "    <PLAYLIST index=\"3\" name=\"Tail\" custom=\"0\"/>\n"
        << "    <PLAYLIST index=\"4\" name=\"Muzzle\" custom=\"1\">\n"
        << "      <FILE path=\"" << b.getFullPathName() << "\"/>\n"
        << "    </PLAYLIST>\n"
        << "  </PLAYLISTS>\n</shooterKit>\n";

    auto element = juce::parseXML (xml);
    CHECK (element != nullptr);

    if (element == nullptr)
        return;

    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary (*element, block);

    ShooterAudioProcessor processor;
    processor.setStateInformation (block.getData(), (int) block.getSize());
    auto& store = processor.getStore();

    CHECK (store.getNumPlaylists() == 5);
    CHECK (store.getPlaylistName (4) == "Muzzle");
    CHECK (store.getMissingCount (0) == 0);
    CHECK (store.getNumFxSlots (0) == 0);
    CHECK (store.getNumFxSlots (4) == 0);
    CHECK (store.getPlaylistVolumeDb (0) == 0.0f);
    CHECK (store.getPlaylistPan (0) == 0.0f);

    // Every lane gets a distinct stable id without reordering the playlist list.
    bool uniqueLanes = true;
    std::array<bool, maxPlaylists> seen {};

    for (int p = 0; p < store.getNumPlaylists(); ++p)
    {
        const auto lane = store.getLaneId (p);
        uniqueLanes = uniqueLanes && lane >= 0 && lane < maxPlaylists && ! seen[(size_t) lane];
        seen[(size_t) lane] = true;
    }

    CHECK (uniqueLanes);

    processor.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 128);
    buffer.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    processor.processBlock (buffer, midi);

    // v0.2 audio path: three non-empty lanes (0.25 + 0.10 + 0.10), stereo sign
    // preserved, neutral lane mix and no inserts.
    CHECK_NEAR (buffer.getSample (0, 0), 0.45f);
    CHECK_NEAR (buffer.getSample (1, 0), -0.45f);

    juce::MemoryBlock resaved;
    processor.getStateInformation (resaved);
    auto resavedXml = juce::AudioProcessor::getXmlFromBinary (resaved.getData(), (int) resaved.getSize());
    CHECK (resavedXml != nullptr);

    if (resavedXml != nullptr)
    {
        CHECK (resavedXml->toString().contains ("version=\"3\""));
        CHECK (resavedXml->toString().contains ("laneId="));
        CHECK (! resavedXml->toString().contains ("FXSLOT"));
    }
}

void testPresetLoadReplacesAndRecallsAudio (const juce::File& dir)
{
    const auto presetRoot = dir.getChildFile ("RecallLibrary");
    auto hit = makeWav (dir, "recall_hit.wav", 48000.0, 300, 0.2f, 2);

    ShooterAudioProcessor source;
    source.getStore().addFiles (0, juce::StringArray { hit.getFullPathName() });
    source.getStore().addFxSlot (0, EffectType::saturation);
    source.getStore().setPlaylistVolume (0, -9.0f);

    PresetLibrary library (presetRoot);
    CHECK (library.save ("User", "Recall", source.createPresetState()).wasOk());
    auto presets = library.scan();
    CHECK (presets.size() == 1);

    if (presets.isEmpty())
        return;

    // Deliberately change the current kit, then load the preset back.
    ShooterAudioProcessor target;
    target.getPresetLibrary().setRootDirectory (presetRoot);
    target.getStore().addFiles (0, juce::StringArray { hit.getFullPathName() });
    target.getStore().addFxSlot (0, EffectType::eq3);
    target.getStore().setPlaylistVolume (0, 6.0f);

    CHECK (target.loadPreset (presets[0].file).wasOk());
    CHECK (target.getStore().getNumFxSlots (0) == 1);
    CHECK_NEAR (target.getStore().getPlaylistVolumeDb (0), -9.0f);

    const auto* slot = target.getStore().getFxSlot (0, 0);
    CHECK (slot != nullptr);

    if (slot != nullptr)
        CHECK (slot->type == EffectType::saturation);

    source.prepareToPlay (48000.0, 512);
    target.prepareToPlay (48000.0, 512);

    juce::AudioBuffer<float> a (2, 256), b (2, 256);
    a.clear();
    b.clear();
    juce::MidiBuffer m1, m2;
    m1.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    m2.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);

    source.processBlock (a, m1);
    target.processBlock (b, m2);

    float maximum = 0.0f;

    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 256; ++i)
            maximum = juce::jmax (maximum, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));

    CHECK (maximum < 1.0e-6f);
    CHECK (std::abs (a.getSample (0, 0)) > 0.0f);

    presetRoot.deleteRecursively();
}

void testLaneMixSmoothsRunningTail (const juce::File& dir)
{
    Engine engine;
    engine.prepare (48000.0, 512);
    engine.setRepeatEnabled (false);
    engine.setRateHz (1.0f);

    auto sample = loadSample (makeWav (dir, "mix_tail.wav", 48000.0, 20000, 0.25f, 2));

    if (sample == nullptr)
    {
        CHECK (false);
        return;
    }

    engine.setPlaylist (0, makeSnapshot ({ itemFor (sample) }));

    std::vector<float> output;

    auto renderBlock = [&] (int frames, juce::MidiBuffer midi)
    {
        juce::AudioBuffer<float> buffer (2, frames);
        buffer.clear();
        engine.process (buffer, midi);

        for (int i = 0; i < frames; ++i)
            output.push_back (buffer.getSample (0, i));
    };

    juce::MidiBuffer noteOn;
    noteOn.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    renderBlock (100, noteOn);

    CHECK_NEAR (output[0], 0.25f);

    // Pull the lane down while the tail is already sounding.
    engine.setLaneMix (0, -24.0f, 0.0f);
    renderBlock (4000, juce::MidiBuffer {});

    bool clickFree = true;

    for (size_t i = 100; i < output.size(); ++i)
        clickFree = clickFree && std::abs (output[i] - output[i - 1]) < 0.01f;

    CHECK (clickFree);

    // Smoothed, not instant: one block later it is still above the target.
    CHECK (output[100] > 0.2f);
    CHECK_NEAR (output.back(), 0.25f * 0.0630957f);

    // Panning the other lane never touches this one.
    engine.setLaneMix (0, -24.0f, 1.0f);
    renderBlock (4800, juce::MidiBuffer {});
    CHECK_NEAR (output.back(), 0.0f);
}

//==============================================================================
// Editor: bottom FX device strip, layout geometry, lane identity and gestures.
// Playlist ownership is driven by real mouse events through
// PlaylistLane::mouseDown (the handler a click reaches), never by a direct
// selector or a test-only setter. Card controls are driven through the exact
// handlers their buttons invoke (Button::onClick, Slider::setValue with a sync
// notification).
//==============================================================================
namespace
{
ShooterAudioProcessorEditor* makeEditor (ShooterAudioProcessor& processor,
                                         std::unique_ptr<juce::AudioProcessorEditor>& owner,
                                         int width, int height)
{
    owner.reset (processor.createEditor());
    auto* editor = dynamic_cast<ShooterAudioProcessorEditor*> (owner.get());

    if (editor != nullptr)
        owner->setSize (width, height);

    return editor;
}

/** True when any button or label in the subtree contains `text`. Used to prove
    a removed control is really gone from the live editor, not just unlinked. */
bool componentTextContains (juce::Component& parent, const juce::String& text)
{
    for (int i = 0; i < parent.getNumChildComponents(); ++i)
    {
        auto* child = parent.getChildComponent (i);

        if (child == nullptr)
            continue;

        if (auto* button = dynamic_cast<juce::TextButton*> (child))
            if (button->getButtonText().containsIgnoreCase (text))
                return true;

        if (auto* label = dynamic_cast<juce::Label*> (child))
            if (label->getText().containsIgnoreCase (text))
                return true;

        if (componentTextContains (*child, text))
            return true;
    }

    return false;
}

/** The event a real click at that local point of the component produces. */
juce::MouseEvent makeClickEvent (juce::Component& target, juce::Point<int> position,
                                 juce::ModifierKeys modifiers)
{
    const auto now = juce::Time::getCurrentTime();

    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(),
                             position.toFloat(), modifiers,
                             1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                             &target, &target, now,
                             position.toFloat(), now, 1, false);
}

/** Sends the event a click on that lane point produces. */
bool clickLane (ShooterAudioProcessorEditor& editor, int playlist, juce::Point<int> position,
                juce::ModifierKeys modifiers = {})
{
    auto* lane = editor.getLaneForPlaylist (playlist);

    if (lane == nullptr)
        return false;

    lane->mouseDown (makeClickEvent (*lane, position, modifiers));
    return true;
}

juce::Point<int> laneHeaderPoint() { return { 60, 12 }; }

juce::Point<int> laneRowPoint (int row)
{
    return { 60, PlaylistLane::headerHeight + row * PlaylistLane::rowHeight
                    + PlaylistLane::rowHeight / 2 };
}

/** Sends the key through PlaylistLane::keyPressed, the handler a focused lane
    reaches. Returns the handler's consumed flag. */
bool pressLaneKey (ShooterAudioProcessorEditor& editor, int playlist, int keyCode,
                   juce::ModifierKeys modifiers = {})
{
    auto* lane = editor.getLaneForPlaylist (playlist);

    if (lane == nullptr)
        return false;

    return lane->keyPressed (juce::KeyPress (keyCode, modifiers, 0));
}
} // namespace

//==============================================================================
// Transient detection: source-channel analysis, gating, spacing and the
// Next Transient edit path.

void testTransientDetectorKnownOnsets()
{
    constexpr double sampleRate = 48000.0;
    constexpr int frames = 96000; // 2 s
    const std::vector<OnsetSpec> onsets = {
        { 4800, 0.8f },    // 0.100 s
        { 16800, 0.4f },   // 0.350 s
        { 28800, 0.2f },   // 0.600 s
        { 57600, 0.05f }   // 1.200 s
    };

    const auto analysis = analyseTransients (makeOnsetBuffer (1, frames, onsets), sampleRate);

    // 2.5 ms hop at 48 kHz = 120 samples; the whole buffer is scanned once.
    CHECK (analysis.framesAnalysed == (frames + 119) / 120);
    CHECK (analysis.onsetFrames.size() == onsets.size());

    for (size_t i = 0; i < juce::jmin (analysis.onsetFrames.size(), onsets.size()); ++i)
        CHECK (analysis.onsetFrames[i] == onsets[i].frame);
}

void testTransientDetectorGates()
{
    constexpr double sampleRate = 48000.0;
    constexpr int frames = 96000;

    juce::AudioBuffer<float> silence (1, frames);
    silence.clear();
    CHECK (analyseTransients (silence, sampleRate).onsetFrames.empty());

    // ~-70 dBFS dither: below the -60 dBFS absolute gate.
    juce::AudioBuffer<float> dither (1, frames);

    for (int i = 0; i < frames; ++i)
        dither.setSample (0, i, 1.0e-4f * (float) ((i % 7) - 3));

    CHECK (analyseTransients (dither, sampleRate).onsetFrames.empty());

    // A sustained tone is one onset at its start, never a run of fake hits.
    juce::AudioBuffer<float> tone (1, frames);

    for (int i = 0; i < frames; ++i)
        tone.setSample (0, i, 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * 440.0f
                                               * (float) i / (float) sampleRate));

    const auto toneAnalysis = analyseTransients (tone, sampleRate);
    CHECK (toneAnalysis.onsetFrames.size() == 1);
    CHECK (! toneAnalysis.onsetFrames.empty() && toneAnalysis.onsetFrames.front() == 0);

    // Weak attack above the gate (-50.5 dBFS).
    const auto weak = analyseTransients (makeOnsetBuffer (1, frames, { { 24000, 0.003f } }),
                                         sampleRate);
    CHECK (weak.onsetFrames.size() == 1);
    CHECK (! weak.onsetFrames.empty() && weak.onsetFrames.front() == 24000);

    // Same attack below the gate (-66 dBFS): digital silence for the detector.
    const auto below = analyseTransients (makeOnsetBuffer (1, frames, { { 24000, 0.0005f } }),
                                          sampleRate);
    CHECK (below.onsetFrames.empty());
}

void testTransientSensitivityMapping()
{
    const TransientSettings defaults;
    const auto middle = makeTransientSettings (0.5);

    // The middle setting is the historical detector, unchanged.
    CHECK (middle.windowSeconds == defaults.windowSeconds);
    CHECK (middle.hopSeconds == defaults.hopSeconds);
    CHECK (middle.lookbackSeconds == defaults.lookbackSeconds);
    CHECK (middle.floorWindowSeconds == defaults.floorWindowSeconds);
    CHECK (middle.minimumSpacingSeconds == defaults.minimumSpacingSeconds);
    CHECK (middle.halfPeakRatio == defaults.halfPeakRatio);
    CHECK (middle.maximumAnalysisSeconds == defaults.maximumAnalysisSeconds);
    CHECK_NEAR ((float) middle.riseDb, (float) defaults.riseDb, 1.0e-9f);
    CHECK_NEAR ((float) middle.floorMarginDb, (float) defaults.floorMarginDb, 1.0e-9f);
    CHECK_NEAR ((float) middle.absoluteGateDb, (float) defaults.absoluteGateDb, 1.0e-9f);

    const auto low = makeTransientSettings (0.0);
    CHECK_NEAR ((float) low.riseDb, 14.0f, 1.0e-9f);
    CHECK_NEAR ((float) low.floorMarginDb, 14.0f, 1.0e-9f);
    CHECK_NEAR ((float) low.absoluteGateDb, -40.0f, 1.0e-9f);

    const auto high = makeTransientSettings (1.0);
    CHECK_NEAR ((float) high.riseDb, 4.0f, 1.0e-9f);
    CHECK_NEAR ((float) high.floorMarginDb, 4.0f, 1.0e-9f);
    CHECK_NEAR ((float) high.absoluteGateDb, -80.0f, 1.0e-9f);

    // Quantization, clamping and non-finite sanitization.
    CHECK (transientSensitivityLevel (0.0) == 0);
    CHECK (transientSensitivityLevel (0.5) == 8);
    CHECK (transientSensitivityLevel (1.0) == 16);
    CHECK (transientSensitivityLevel (-5.0) == 0);
    CHECK (transientSensitivityLevel (5.0) == 16);
    CHECK (transientSensitivityLevel (std::numeric_limits<double>::quiet_NaN()) == 8);
    CHECK (transientSensitivityLevel (std::numeric_limits<double>::infinity()) == 8);
    CHECK (transientSensitivityForLevel (8) == 0.5);
    CHECK (makeTransientSettings (5.0).absoluteGateDb == high.absoluteGateDb);
    CHECK (makeTransientSettings (-5.0).absoluteGateDb == low.absoluteGateDb);
    CHECK (makeTransientSettings (std::numeric_limits<double>::quiet_NaN()).absoluteGateDb
           == middle.absoluteGateDb);
}

void testTransientSensitivitySelection()
{
    constexpr double sampleRate = 48000.0;
    constexpr int frames = 48000;
    constexpr int strongFrame = 6000;
    constexpr int mediumFrame = 18000;
    constexpr int weakFrame = 30000;
    constexpr int faintFrame = 42000;

    // Strong -1.9 dBFS, medium -46 dBFS, weak -62 dBFS, faint -70.5 dBFS.
    const auto buffer = makeOnsetBuffer (1, frames, {
        { strongFrame, 0.8f },
        { mediumFrame, 0.005f },
        { weakFrame, 0.0008f },
        { faintFrame, 0.0003f }
    });

    const auto low = analyseTransients (buffer, sampleRate, makeTransientSettings (0.0));
    CHECK (low.onsetFrames.size() == 1);
    if (! low.onsetFrames.empty())
        CHECK (low.onsetFrames.front() == strongFrame);

    const auto middle = analyseTransients (buffer, sampleRate, makeTransientSettings (0.5));
    CHECK (middle.onsetFrames.size() == 2);
    if (middle.onsetFrames.size() == 2)
    {
        CHECK (middle.onsetFrames[0] == strongFrame);
        CHECK (middle.onsetFrames[1] == mediumFrame);
    }

    const auto high = analyseTransients (buffer, sampleRate, makeTransientSettings (1.0));
    CHECK (high.onsetFrames.size() == 4);
    if (high.onsetFrames.size() == 4)
    {
        CHECK (high.onsetFrames[0] == strongFrame);
        CHECK (high.onsetFrames[1] == mediumFrame);
        CHECK (high.onsetFrames[2] == weakFrame);
        CHECK (high.onsetFrames[3] == faintFrame);
    }

    // The default argument still means the 0.3.3 behaviour.
    const auto baseline = analyseTransients (buffer, sampleRate);
    CHECK (baseline.onsetFrames == middle.onsetFrames);
}

void testTransientDetectorMinimumSpacing()
{
    constexpr double sampleRate = 48000.0;
    constexpr int frames = 48000;

    // 10 ms apart: below the documented 30 ms minimum, so only the first
    // onset is accepted.
    const auto close = analyseTransients (
        makeOnsetBuffer (1, frames, { { 12000, 0.8f }, { 12480, 0.8f } }), sampleRate);
    CHECK (close.onsetFrames.size() == 1);
    CHECK (! close.onsetFrames.empty() && close.onsetFrames.front() == 12000);

    // Exactly 30 ms apart: accepted.
    const auto exact = analyseTransients (
        makeOnsetBuffer (1, frames, { { 12000, 0.8f }, { 13440, 0.8f } }), sampleRate);
    CHECK (exact.onsetFrames.size() == 2);

    // 40 ms apart: accepted, and both are sample-accurate.
    const auto apart = analyseTransients (
        makeOnsetBuffer (1, frames, { { 12000, 0.8f }, { 13920, 0.8f } }), sampleRate);
    CHECK (apart.onsetFrames.size() == 2);

    if (apart.onsetFrames.size() == 2)
    {
        CHECK (apart.onsetFrames[0] == 12000);
        CHECK (apart.onsetFrames[1] == 13920);
    }
}

void testTransientDetectorSampleRates()
{
    const double rates[] = { 44100.0, 48000.0, 96000.0 };

    for (const auto rate : rates)
    {
        const auto frames = (int) rate;
        const auto analysis = analyseTransients (
            makeOnsetBuffer (1, frames, { { (int) (rate * 0.25), 0.7f },
                                          { (int) (rate * 0.60), 0.3f } }), rate);

        CHECK (analysis.onsetFrames.size() == 2);

        if (analysis.onsetFrames.size() == 2)
        {
            CHECK (std::abs ((double) analysis.onsetFrames[0] / rate - 0.25) < 0.002);
            CHECK (std::abs ((double) analysis.onsetFrames[1] / rate - 0.60) < 0.002);
        }
    }
}

void testTransientDetectorStereo()
{
    constexpr double sampleRate = 48000.0;
    constexpr int frames = 96000;

    // Onsets exclusive to the left and right channels, then one on both.
    const auto analysis = analyseTransients (
        makeOnsetBuffer (2, frames, { { 4800, 0.6f, 0 },
                                      { 14400, 0.6f, 1 },
                                      { 28800, 0.6f, -1 } }), sampleRate);

    CHECK (analysis.onsetFrames.size() == 3);

    if (analysis.onsetFrames.size() == 3)
    {
        CHECK (analysis.onsetFrames[0] == 4800);
        CHECK (analysis.onsetFrames[1] == 14400);
        CHECK (analysis.onsetFrames[2] == 28800);
    }
}

void testTransientDetectorBoundedWork()
{
    constexpr double sampleRate = 48000.0;
    const auto frames = (int) (sampleRate * 120.0); // the store's maximum
    const auto onsetFrame = frames - 48000;         // 119 s

    const auto buffer = makeOnsetBuffer (1, frames, { { onsetFrame, 0.8f } });

    const auto started = juce::Time::getMillisecondCounterHiRes();
    const auto analysis = analyseTransients (buffer, sampleRate);
    const auto elapsed = juce::Time::getMillisecondCounterHiRes() - started;

    std::cout << "Transient analysis of 120 s: " << elapsed << " ms, "
              << analysis.framesAnalysed << " envelope frames" << std::endl;

    // One linear pass over the buffer, never a nested rescan per lookup.
    CHECK (analysis.framesAnalysed == (frames + 119) / 120);
    CHECK (analysis.onsetFrames.size() == 1);

    if (! analysis.onsetFrames.empty())
        CHECK (analysis.onsetFrames.front() == onsetFrame);
}

void testNextTransientStorePersistenceAndAudition (const juce::File& dir)
{
    constexpr double sampleRate = 48000.0;
    constexpr int frames = 48000;      // 1 s
    constexpr int firstOnset = 6000;   // 0.125 s
    constexpr int secondOnset = 18000; // 0.375 s
    constexpr int thirdOnset = 30000;  // 0.625 s

    auto file = makeTransientWav (dir, "next_transient.wav", sampleRate, frames, 1,
                                  { { firstOnset, 0.8f }, { secondOnset, 0.6f },
                                    { thirdOnset, 0.4f } });
    CHECK (file.existsAsFile());

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    CHECK (store.addFiles (0, juce::StringArray { file.getFullPathName() }) == 1);

    const auto* initial = store.getEntry (0, 0);
    CHECK (initial != nullptr && initial->sample != nullptr);

    if (initial == nullptr || initial->sample == nullptr)
        return;

    // Settings that every tap must leave alone.
    store.applyEdit ({ { 0, 0 } }, EditField::TrimEnd, 0.80);
    store.applyEdit ({ { 0, 0 } }, EditField::Tune, 3.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Pan, -0.25);
    store.applyEdit ({ { 0, 0 } }, EditField::Level, -2.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Reverse, 1.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Invert, 1.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Swap, 1.0);

    // A second entry sharing the decoded file: the onset cache is shared, but
    // the edits stay per entry.
    CHECK (store.addFiles (1, juce::StringArray { file.getFullPathName() }) == 1);

    const auto analysisBefore = store.getTransientAnalysisCount();
    double value = 0.0;

    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    CHECK (store.getTransientAnalysisCount() == analysisBefore + 1);
    CHECK_NEAR ((float) value, (float) firstOnset / (float) frames, 1.0e-4f);

    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    const auto* afterFirst = store.getEntry (0, 0);
    CHECK (afterFirst != nullptr);

    if (afterFirst != nullptr)
    {
        CHECK_NEAR ((float) afterFirst->edit.start, (float) firstOnset / (float) frames, 1.0e-4f);
        CHECK_NEAR ((float) afterFirst->edit.end, 0.8f);
        CHECK_NEAR (afterFirst->edit.tuneSemitones, 3.0f);
        CHECK_NEAR (afterFirst->edit.pan, -0.25f);
        CHECK_NEAR (afterFirst->edit.levelDb, -2.0f);
        CHECK (afterFirst->edit.reverse);
        CHECK (afterFirst->edit.invert);
        CHECK (afterFirst->edit.swapChannels);
    }

    const auto* shared = store.getEntry (1, 0);
    CHECK (shared != nullptr && shared->edit.start == 0.0);

    // Second and third taps strictly advance; the cache is not re-run.
    const auto startAfterFirst = store.getEntry (0, 0)->edit.start;
    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    CHECK (value > startAfterFirst);
    CHECK (store.getTransientAnalysisCount() == analysisBefore + 1);
    CHECK_NEAR ((float) value, (float) secondOnset / (float) frames, 1.0e-4f);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    const auto startAfterSecond = store.getEntry (0, 0)->edit.start;
    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    CHECK (value > startAfterSecond);
    CHECK_NEAR ((float) value, (float) thirdOnset / (float) frames, 1.0e-4f);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    // No onset left before End: no change, no wrap.
    const auto startAfterThird = store.getEntry (0, 0)->edit.start;
    CHECK (! store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start, (float) startAfterThird, 1.0e-6f);

    // Trim-end boundary: the third onset is outside [Start, End).
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, 0.0);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimEnd, 0.50);

    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);
    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    const auto beforeBoundary = store.getEntry (0, 0)->edit.start;
    CHECK (! store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start, (float) beforeBoundary, 1.0e-6f);
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.end, 0.5f);

    // An onset exactly at End is not before End.
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, 0.0);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimEnd, (double) secondOnset / (double) frames);

    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value)); // first onset
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    const auto atBoundaryStart = store.getEntry (0, 0)->edit.start;
    CHECK (! store.findNextTransientStart ({ 0, 0 }, 0.5, value)); // second is exactly at End
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start, (float) atBoundaryStart, 1.0e-6f);

    // Restore a normal range and land Start on the second onset for the
    // persistence and audition checks.
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, 0.0);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimEnd, 0.80);

    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);
    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    const auto committedStart = store.getEntry (0, 0)->edit.start;
    CHECK_NEAR ((float) committedStart, (float) secondOnset / (float) frames, 1.0e-4f);

    // Remove the shared lane so the audition renders only lane 0.
    store.clear (1);

    juce::MemoryBlock block;
    processor.getStateInformation (block);

    ShooterAudioProcessor restored;
    restored.setStateInformation (block.getData(), (int) block.getSize());

    const auto* restoredEntry = restored.getStore().getEntry (0, 0);
    CHECK (restoredEntry != nullptr);

    if (restoredEntry != nullptr)
    {
        CHECK_NEAR ((float) restoredEntry->edit.start, (float) committedStart, 1.0e-5f);
        CHECK_NEAR ((float) restoredEntry->edit.end, 0.8f);
        CHECK_NEAR (restoredEntry->edit.tuneSemitones, 3.0f);
        CHECK_NEAR (restoredEntry->edit.pan, -0.25f);
        CHECK_NEAR (restoredEntry->edit.levelDb, -2.0f);
        CHECK (restoredEntry->edit.reverse);
        CHECK (restoredEntry->edit.invert);
        CHECK (restoredEntry->edit.swapChannels);
    }

    // Reverse was restored above. Disable it for this check: reverse starts
    // at Trim End, so its first block cannot demonstrate a Trim Start edit.
    const auto firstBlockPeak = [&] (ShooterAudioProcessor& player)
    {
        player.getStore().applyEdit ({ { 0, 0 } }, EditField::Reverse, 0.0);
        player.prepareToPlay (sampleRate, 512);
        juce::AudioBuffer<float> audio (2, 256);
        audio.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        player.processBlock (audio, midi);
        return audio.getMagnitude (0, 0, audio.getNumSamples());
    };
    CHECK (firstBlockPeak (restored) > 0.01f);

    ShooterAudioProcessor untrimmed;
    untrimmed.setStateInformation (block.getData(), (int) block.getSize());
    untrimmed.getStore().applyEdit ({ { 0, 0 } }, EditField::TrimStart, 0.0);
    CHECK (firstBlockPeak (untrimmed) < 1.0e-6f);
}

void testNextTransientSensitivityAndCache (const juce::File& dir)
{
    constexpr double sampleRate = 48000.0;
    constexpr int frames = 48000;
    constexpr int strongFrame = 6000;
    constexpr int mediumFrame = 18000;
    constexpr int weakFrame = 30000;

    auto file = makeTransientWav (dir, "sensitivity_transient.wav", sampleRate, frames, 1,
                                  { { strongFrame, 0.8f },
                                    { mediumFrame, 0.005f },
                                    { weakFrame, 0.0008f } });
    CHECK (file.existsAsFile());

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    CHECK (store.addFiles (0, juce::StringArray { file.getFullPathName() }) == 1);

    // Settings the tool must never touch.
    store.applyEdit ({ { 0, 0 } }, EditField::TrimEnd, 0.90);
    store.applyEdit ({ { 0, 0 } }, EditField::Reverse, 1.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Invert, 1.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Swap, 1.0);

    auto resetStart = [&] { store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, 0.0); };
    auto currentStart = [&] { return store.getEntry (0, 0)->edit.start; };

    const auto initialAnalyses = store.getTransientAnalysisCount();
    double value = -1.0;

    // Default: strong then medium, and a third tap is a no-op.
    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    CHECK_NEAR ((float) value, (float) strongFrame / (float) frames, 1.0e-4f);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    CHECK_NEAR ((float) value, (float) mediumFrame / (float) frames, 1.0e-4f);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    const auto defaultEnd = currentStart();
    CHECK (! store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    CHECK_NEAR ((float) currentStart(), (float) defaultEnd, 1.0e-6f);
    CHECK (store.getTransientAnalysisCount() == initialAnalyses + 1);
    CHECK (store.getTransientCacheSize() == 1);

    // Low: only the strong attack; medium and weak are below the gate.
    resetStart();
    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.0, value));
    CHECK_NEAR ((float) value, (float) strongFrame / (float) frames, 1.0e-4f);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    const auto lowEnd = currentStart();
    CHECK (! store.findNextTransientStart ({ 0, 0 }, 0.0, value));
    CHECK_NEAR ((float) currentStart(), (float) lowEnd, 1.0e-6f);
    CHECK (store.getTransientAnalysisCount() == initialAnalyses + 2);

    // The low-level list is reused, not re-analysed.
    resetStart();
    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.0, value));
    CHECK_NEAR ((float) value, (float) strongFrame / (float) frames, 1.0e-4f);
    CHECK (store.getTransientAnalysisCount() == initialAnalyses + 2);

    // High: all three attacks, and only one extra analysis.
    resetStart();
    CHECK (store.findNextTransientStart ({ 0, 0 }, 1.0, value));
    CHECK_NEAR ((float) value, (float) strongFrame / (float) frames, 1.0e-4f);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    CHECK (store.findNextTransientStart ({ 0, 0 }, 1.0, value));
    CHECK_NEAR ((float) value, (float) mediumFrame / (float) frames, 1.0e-4f);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    CHECK (store.findNextTransientStart ({ 0, 0 }, 1.0, value));
    CHECK_NEAR ((float) value, (float) weakFrame / (float) frames, 1.0e-4f);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);

    const auto highEnd = currentStart();
    CHECK (! store.findNextTransientStart ({ 0, 0 }, 1.0, value));
    CHECK_NEAR ((float) currentStart(), (float) highEnd, 1.0e-6f);
    CHECK (store.getTransientAnalysisCount() == initialAnalyses + 3);

    // Returning to the middle setting uses the valid middle list, never the
    // high or low one.
    resetStart();
    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    CHECK_NEAR ((float) value, (float) strongFrame / (float) frames, 1.0e-4f);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);
    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    CHECK_NEAR ((float) value, (float) mediumFrame / (float) frames, 1.0e-4f);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);
    CHECK (! store.findNextTransientStart ({ 0, 0 }, 0.5, value));
    CHECK (store.getTransientAnalysisCount() == initialAnalyses + 3);

    // Non-finite and out-of-range inputs are sanitized into the cached
    // middle/high levels instead of creating a new analysis.
    resetStart();
    CHECK (store.findNextTransientStart ({ 0, 0 },
                                         std::numeric_limits<double>::quiet_NaN(), value));
    CHECK_NEAR ((float) value, (float) strongFrame / (float) frames, 1.0e-4f);
    store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, value);
    CHECK (store.findNextTransientStart ({ 0, 0 }, 5.0, value));
    CHECK_NEAR ((float) value, (float) mediumFrame / (float) frames, 1.0e-4f);
    CHECK (store.getTransientAnalysisCount() == initialAnalyses + 3);

    // Every other setting is untouched by the transient lookup and edit.
    const auto* entry = store.getEntry (0, 0);
    CHECK (entry != nullptr);

    if (entry != nullptr)
    {
        CHECK_NEAR ((float) entry->edit.end, 0.90f, 1.0e-6f);
        CHECK (entry->edit.reverse);
        CHECK (entry->edit.invert);
        CHECK (entry->edit.swapChannels);
    }

    // All 17 levels are analysed at most once each, and a second sweep is
    // cache-only.
    for (int level = 0; level < transientSensitivityLevels; ++level)
    {
        resetStart();
        double onset = 0.0;
        CHECK (store.findNextTransientStart ({ 0, 0 },
                                             transientSensitivityForLevel (level), onset));
        CHECK (onset > 0.0);
    }

    CHECK (store.getTransientAnalysisCount() == initialAnalyses + transientSensitivityLevels);
    CHECK (store.getTransientCacheSize() == transientSensitivityLevels);

    for (int level = 0; level < transientSensitivityLevels; ++level)
    {
        resetStart();
        double onset = 0.0;
        CHECK (store.findNextTransientStart ({ 0, 0 },
                                             transientSensitivityForLevel (level), onset));
    }

    CHECK (store.getTransientAnalysisCount() == initialAnalyses + transientSensitivityLevels);
}

void testTransientCacheIsBounded (const juce::File& dir)
{
    constexpr double sampleRate = 48000.0;
    constexpr int frames = 48000;

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();

    for (int lane = 0; lane < 4; ++lane)
    {
        auto file = makeTransientWav (dir, "cache_bound_" + juce::String (lane) + ".wav",
                                      sampleRate, frames, 1, { { 6000, 0.8f } });
        CHECK (file.existsAsFile());
        CHECK (store.addFiles (lane, juce::StringArray { file.getFullPathName() }) == 1);
    }

    const auto initialAnalyses = store.getTransientAnalysisCount();
    double value = 0.0;

    for (int lane = 0; lane < 4; ++lane)
        for (int level = 0; level < transientSensitivityLevels; ++level)
        {
            store.applyEdit ({ { lane, 0 } }, EditField::TrimStart, 0.0);
            CHECK (store.findNextTransientStart ({ lane, 0 },
                                                 transientSensitivityForLevel (level), value));
        }

    CHECK (store.getTransientAnalysisCount()
           == initialAnalyses + 4 * transientSensitivityLevels);
    CHECK (store.getTransientCacheSize() <= store.getTransientCacheCapacity());
    CHECK (store.getTransientCacheSize() < 4 * transientSensitivityLevels);
}

void testEditorLayoutGeometry()
{
    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    store.addFxSlot (0, EffectType::transientShaper);
    store.addFxSlot (0, EffectType::disperser);
    store.addFxSlot (0, EffectType::eq3);
    store.addFxSlot (0, EffectType::saturation);

    std::unique_ptr<juce::AudioProcessorEditor> owner;
    auto* editor = makeEditor (processor, owner, 1280, 860);
    CHECK (editor != nullptr);

    if (editor == nullptr)
        return;

    const int sizes[][2] = { { 1280, 860 }, { 1120, 800 } };

    for (const auto& size : sizes)
    {
        owner->setSize (size[0], size[1]);

        const auto playlist = editor->getPlaylistAreaBounds();
        const auto sample = editor->getSampleEditorBounds();
        const auto strip = editor->getFxChainBounds();

        // Required order: playlists, then the sample editor, then FX at the very
        // bottom above the footer.
        CHECK (playlist.getBottom() <= sample.getY());
        CHECK (sample.getBottom() <= strip.getY());
        CHECK (strip.getBottom() <= editor->getFooterBounds().getY());
        CHECK (playlist.getHeight() >= 180);
        CHECK (sample.getHeight() >= 160);
        CHECK (strip.getHeight() >= 230);

        auto& chain = editor->getFxChain();
        CHECK (chain.getNumCards() == 4);
        CHECK (chain.getAddCard().getWidth() >= 120);

        // The compact header is a read-only label naming the edited lane.
        CHECK (chain.getHeaderTitleText() == "FX CHAIN / TRANSIENT");

        int lastRight = -1;

        for (int i = 0; i < chain.getNumCards(); ++i)
        {
            auto* card = chain.getCard (i);
            CHECK (card != nullptr);

            if (card == nullptr)
                continue;

            const auto* slot = store.getFxSlot (0, i);
            CHECK (slot != nullptr);

            if (slot != nullptr)
                CHECK (card->getSlotId() == slot->id);

            CHECK (card->getPlaylistIndex() == 0);
            CHECK (card->getWidth() >= FxDeviceCard::minWidth);
            CHECK (card->getX() >= lastRight);
            CHECK (card->getHeight() >= 150);
            lastRight = card->getRight();

            CHECK (card->getHeaderBounds().getHeight() == FxDeviceCard::headerHeight);
            CHECK (card->getHeaderBounds().contains (card->getBypassButton().getBounds()));
            CHECK (card->getHeaderBounds().contains (card->getMoveEarlierButton().getBounds()));
            CHECK (card->getHeaderBounds().contains (card->getMoveLaterButton().getBounds()));
            CHECK (card->getHeaderBounds().contains (card->getRemoveButton().getBounds()));

            const auto expectedParams = getEffectDescriptorForModel (
                card->getType(), slot != nullptr ? slot->modelVersion : 0).numParams;
            CHECK (card->getNumParamControls() == expectedParams);

            // No control may leave the card, and every knob keeps a usable size,
            // at both the default and the minimum editor size.
            for (int p = 0; p < card->getNumParamControls(); ++p)
            {
                const auto cell = card->getParamBounds (p);
                CHECK (! cell.isEmpty());
                CHECK (cell.getBottom() <= card->getHeight());
                CHECK (cell.getWidth() >= 70);
                CHECK (cell.getHeight() >= 50);

                auto& slider = card->getParamSlider (p);
                auto& value = card->getParamValueLabel (p);
                CHECK (card->getLocalBounds().contains (slider.getBounds()));
                CHECK (card->getLocalBounds().contains (value.getBounds()));
                CHECK (slider.getBounds().getHeight() >= 18);
                CHECK (slider.getBounds().getWidth() >= 18);
            }
        }

        // + card sits after the last effect, never before the chain.
        CHECK (chain.getAddCard().getX() > lastRight);
        CHECK (chain.getAddCard().getY() == 0);

        if (size[0] >= 1280)
            CHECK (chain.getAddCard().getRight() <= chain.getVisibleCardsWidth());
    }

    // Four default lanes and no lower lane-tab row: the strip header is text.
    CHECK (store.getNumPlaylists() == 4);
}

void testEditorEmptyChainHasNoDecorativeCards()
{
    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    const auto empty = store.addCustomPlaylist ("Empty");

    std::unique_ptr<juce::AudioProcessorEditor> owner;
    auto* editor = makeEditor (processor, owner, 1280, 860);
    CHECK (editor != nullptr);

    if (editor == nullptr || empty < 0)
        return;

    // A click on the empty lane's header is what gives it the strip.
    CHECK (clickLane (*editor, empty, laneHeaderPoint()));
    auto& chain = editor->getFxChain();

    CHECK (editor->getActivePlaylist() == empty);
    CHECK (editor->getActiveLaneId() == store.getLaneId (empty));
    CHECK (chain.getHeaderTitleText() == "FX CHAIN / EMPTY");
    CHECK (store.getNumFxSlots (empty) == 0);
    CHECK (chain.getNumCards() == 0);
    CHECK (chain.getAddCard().getX() <= 8);
    CHECK (chain.getAddCard().getRight() <= chain.getVisibleCardsWidth());

    // One click on the real + type button inserts the first effect.
    chain.getAddCard().getAddButton (EffectType::eq3).onClick();
    CHECK (store.getNumFxSlots (empty) == 1);
    CHECK (chain.getNumCards() == 1);
    CHECK (chain.getCard (0) != nullptr);

    if (auto* card = chain.getCard (0))
        CHECK (card->getType() == EffectType::eq3);

    CHECK (chain.getAddCard().getX() > (chain.getCard (0) != nullptr
                                            ? chain.getCard (0)->getRight() : 0));
}

void testEditorChainGestures()
{
    ShooterAudioProcessor processor;
    auto& store = processor.getStore();

    std::unique_ptr<juce::AudioProcessorEditor> owner;
    auto* editor = makeEditor (processor, owner, 1280, 860);
    CHECK (editor != nullptr);

    if (editor == nullptr)
        return;

    // Clicking a lane header is what chooses its chain for the bottom strip.
    CHECK (clickLane (*editor, 2, laneHeaderPoint()));
    CHECK (editor->getActivePlaylist() == 2);
    CHECK (editor->getActiveLaneId() == store.getLaneId (2));

    auto& chain = editor->getFxChain();
    auto& addCard = chain.getAddCard();

    CHECK (chain.getNumCards() == 0);
    addCard.getAddButton (EffectType::disperser).onClick();
    CHECK (store.getNumFxSlots (2) == 1);
    CHECK (chain.getNumCards() == 1);

    auto* card = chain.getCard (0);
    CHECK (card != nullptr);

    if (card == nullptr)
        return;

    CHECK (card->getType() == EffectType::disperser);
    CHECK (card->getModelVersion() == 1);
    CHECK (card->getNumParamControls() == 4);
    CHECK (card->getParamSlider (3).getRange().getEnd() == 16.0);
    CHECK (editor->getSelectedRackSlot() == card->getSlotId());
    CHECK (card->getRight() <= chain.getVisibleCardsWidth());

    // Inline parameter edit through the card's own rotary.
    card->getParamSlider (1).setValue (5200.0, juce::sendNotificationSync);
    const auto* slot = store.getFxSlot (2, 0);
    CHECK (slot != nullptr);

    if (slot != nullptr)
    {
        CHECK_NEAR (slot->param (1), 5200.0f);
        CHECK (card->getParamValueLabel (1).getText().contains ("5200"));
    }

    // Header bypass: word and state, then back on.
    card->getBypassButton().onClick();
    CHECK (card->isBypassed());
    CHECK (card->getBypassButton().getButtonText() == "BYP");
    CHECK (store.getFxSlot (2, 0) != nullptr && store.getFxSlot (2, 0)->bypassed);
    card->getBypassButton().onClick();
    CHECK (! card->isBypassed());
    CHECK (card->getBypassButton().getButtonText() == "ON");

    // Two more types: three different cards, adjacent, in signal order.
    addCard.getAddButton (EffectType::eq3).onClick();
    addCard.getAddButton (EffectType::saturation).onClick();
    CHECK (store.getNumFxSlots (2) == 3);
    CHECK (chain.getNumCards() == 3);

    int lastRight = -1;

    for (int i = 0; i < chain.getNumCards(); ++i)
    {
        auto* current = chain.getCard (i);
        CHECK (current != nullptr);

        if (current == nullptr)
            continue;

        CHECK (current->getX() >= lastRight);
        lastRight = current->getRight();
    }

    CHECK (chain.getAddCard().getX() > lastRight);

    // Reorder through the card's own < button: slot ids and parameter identity
    // stay with their device.
    auto& last = *chain.getCard (2);
    const auto lastId = last.getSlotId();
    const auto middleId = chain.getCard (1)->getSlotId();
    last.getMoveEarlierButton().onClick();

    const auto* moved = store.getFxSlot (2, 1);
    const auto* pushed = store.getFxSlot (2, 2);
    CHECK (moved != nullptr && moved->id == lastId);
    CHECK (pushed != nullptr && pushed->id == middleId);
    CHECK (chain.getCard (1) != nullptr && chain.getCard (1)->getSlotId() == lastId);

    // Remove through the card's own X button.
    auto* doomed = chain.getCard (1);
    CHECK (doomed != nullptr);

    if (doomed != nullptr)
    {
        const auto removedId = doomed->getSlotId();
        doomed->getRemoveButton().onClick();
        CHECK (store.getFxSlotById (2, removedId) == nullptr);
        CHECK (chain.getCardForSlot (removedId) == nullptr);
    }

    CHECK (store.getNumFxSlots (2) == 2);
    CHECK (chain.getNumCards() == 2);
    CHECK (editor->getActivePlaylist() == 2);
    CHECK (editor->getActiveLaneId() == store.getLaneId (2));

    // Reordering, editing and removing never changed the waveform selection.
    CHECK (editor->isEntrySelected ({ 2, 0 }) == false);

    // The strip reveals an appended card once the chain is wider than the view.
    CHECK (clickLane (*editor, 0, laneHeaderPoint()));
    CHECK (editor->getActivePlaylist() == 0);

    while (store.getNumFxSlots (0) < maxFxSlots)
        addCard.getAddButton (EffectType::transientShaper).onClick();

    CHECK (chain.getNumCards() == maxFxSlots);
    CHECK (chain.getCardsContentWidth() >= chain.getVisibleCardsWidth());
    CHECK (chain.getViewport().getViewPositionX() >= 0);
    CHECK (! addCard.getAddButton (EffectType::transientShaper).isEnabled());
}

void testEditorFxChainFollowsPlaylistClicks (const juce::File& dir)
{
    ShooterAudioProcessor processor;
    auto& store = processor.getStore();

    auto firstHit = makeWav (dir, "click_transient_a.wav", 48000.0, 600, 0.22f, 2);
    auto secondHit = makeWav (dir, "click_transient_b.wav", 48000.0, 500, 0.18f, 2);
    auto kickHit = makeWav (dir, "click_kick.wav", 48000.0, 400, 0.30f, 2);

    CHECK (store.addFiles (0, juce::StringArray { firstHit.getFullPathName(),
                                                  secondHit.getFullPathName() }) == 2);
    CHECK (store.addFiles (1, juce::StringArray { kickHit.getFullPathName() }) == 1);

    const auto custom = store.addCustomPlaylist ("Muzzle");
    CHECK (custom == 4);

    if (custom < 0)
        return;

    CHECK (store.addFiles (custom, juce::StringArray { firstHit.getFullPathName() }) == 1);

    // Every lane owns an independent chain before the editor exists.
    CHECK (store.addFxSlot (0, EffectType::transientShaper));
    CHECK (store.addFxSlot (0, EffectType::eq3));
    CHECK (store.addFxSlot (1, EffectType::saturation));
    CHECK (store.addFxSlot (custom, EffectType::comp3));

    std::unique_ptr<juce::AudioProcessorEditor> owner;
    auto* editor = makeEditor (processor, owner, 1280, 860);
    CHECK (editor != nullptr);

    if (editor == nullptr)
        return;

    auto& chain = editor->getFxChain();

    // The constructor resolves lane 0, and the compact header names it.
    CHECK (editor->getActivePlaylist() == 0);
    CHECK (chain.getHeaderTitleText() == "FX CHAIN / TRANSIENT");

    // 1. Empty lane: a header click alone gives it the strip.
    CHECK (clickLane (*editor, 3, laneHeaderPoint()));
    CHECK (editor->getActivePlaylist() == 3);
    CHECK (editor->getActiveLaneId() == store.getLaneId (3));
    CHECK (chain.getNumCards() == 0);
    CHECK (chain.getHeaderTitleText() == "FX CHAIN / TAIL");
    CHECK (store.getNumFxSlots (editor->getActivePlaylist()) == 0);

    // 2. Empty lane body: clicking below the last row still claims the strip and
    //    clears the previous sample selection, exactly as before.
    CHECK (clickLane (*editor, 0, laneRowPoint (0)));
    CHECK (editor->isEntrySelected ({ 0, 0 }));
    CHECK (clickLane (*editor, 3, laneRowPoint (0)));
    CHECK (editor->getActivePlaylist() == 3);
    CHECK (! editor->isEntrySelected ({ 0, 0 }));

    // 3. Populated lane, normal sample click: selection and ownership together.
    CHECK (clickLane (*editor, 0, laneRowPoint (0)));
    CHECK (editor->getActivePlaylist() == 0);
    CHECK (editor->isEntrySelected ({ 0, 0 }));
    CHECK (! editor->isEntrySelected ({ 0, 1 }));
    CHECK (chain.getNumCards() == 2);
    CHECK (chain.getHeaderTitleText() == "FX CHAIN / TRANSIENT");
    CHECK (chain.getCard (0) != nullptr && chain.getCard (0)->getPlaylistIndex() == 0);

    // 4. Shift changes the sample range and keeps the clicked lane active.
    CHECK (clickLane (*editor, 0, laneRowPoint (1),
                      juce::ModifierKeys (juce::ModifierKeys::shiftModifier)));
    CHECK (editor->getActivePlaylist() == 0);
    CHECK (editor->isEntrySelected ({ 0, 0 }));
    CHECK (editor->isEntrySelected ({ 0, 1 }));

    // 5. Ctrl-click in another lane toggles that sample, keeps the earlier
    //    selection and follows the click. One event toggles exactly once.
    const auto ctrl = juce::ModifierKeys (juce::ModifierKeys::ctrlModifier);
    CHECK (clickLane (*editor, 1, laneRowPoint (0), ctrl));
    CHECK (editor->getActivePlaylist() == 1);
    CHECK (editor->isEntrySelected ({ 1, 0 }));
    CHECK (editor->isEntrySelected ({ 0, 0 }));
    CHECK (editor->isEntrySelected ({ 0, 1 }));
    CHECK (chain.getNumCards() == 1);
    CHECK (chain.getHeaderTitleText() == "FX CHAIN / KICK");
    CHECK (clickLane (*editor, 1, laneRowPoint (0), ctrl));
    CHECK (! editor->isEntrySelected ({ 1, 0 }));
    CHECK (clickLane (*editor, 1, laneRowPoint (0), ctrl));
    CHECK (editor->isEntrySelected ({ 1, 0 }));

    // 6. Switching back restores lane 0's own chain, not lane 1's.
    CHECK (clickLane (*editor, 0, laneHeaderPoint()));
    CHECK (editor->getActivePlaylist() == 0);
    CHECK (chain.getNumCards() == 2);
    CHECK (store.getNumFxSlots (0) == 2);
    CHECK (store.getNumFxSlots (1) == 1);
    CHECK (chain.getCard (0) != nullptr
           && chain.getCard (0)->getType() == EffectType::transientShaper);
    CHECK (chain.getCard (1) != nullptr && chain.getCard (1)->getType() == EffectType::eq3);

    // 7. Custom lane: a click owns it and + appends only there.
    CHECK (clickLane (*editor, custom, laneRowPoint (0)));
    CHECK (editor->getActivePlaylist() == custom);
    CHECK (editor->isEntrySelected ({ custom, 0 }));
    CHECK (chain.getHeaderTitleText() == "FX CHAIN / MUZZLE");
    CHECK (chain.getNumCards() == 1);

    chain.getAddCard().getAddButton (EffectType::disperser).onClick();
    CHECK (store.getNumFxSlots (custom) == 2);
    CHECK (store.getNumFxSlots (0) == 2);
    CHECK (store.getNumFxSlots (1) == 1);
    CHECK (store.getNumFxSlots (3) == 0);
    CHECK (editor->getActivePlaylist() == custom);
    CHECK (chain.getNumCards() == 2);

    // 8. FX interaction never retargets the strip and never touches selection.
    auto* card = chain.getCard (1);
    CHECK (card != nullptr);

    if (card != nullptr)
    {
        card->mouseDown (makeClickEvent (*card, { 20, 80 }, juce::ModifierKeys()));
        CHECK (editor->getSelectedRackSlot() == card->getSlotId());
        CHECK (editor->getSelectedRackPlaylist() == custom);
        CHECK (editor->getActivePlaylist() == custom);

        card->getParamSlider (0).setValue (card->getParamSlider (0).getValue() + 1.0,
                                           juce::sendNotificationSync);
        CHECK (editor->getActivePlaylist() == custom);
        card->getBypassButton().onClick();
        CHECK (editor->getActivePlaylist() == custom);
        card->getMoveEarlierButton().onClick();
        CHECK (editor->getActivePlaylist() == custom);
        CHECK (editor->isEntrySelected ({ custom, 0 }));
        CHECK (! editor->isEntrySelected ({ 0, 0 }));
    }

    // 9. Host/MIDI playback does not change the edited lane either.
    CHECK (clickLane (*editor, 1, laneHeaderPoint()));
    CHECK (editor->getActivePlaylist() == 1);
    processor.prepareToPlay (48000.0, 512);

    {
        juce::AudioBuffer<float> audio (2, 512);
        audio.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        processor.processBlock (audio, midi);
        CHECK (editor->getActivePlaylist() == 1);

        audio.clear();
        juce::MidiBuffer empty;
        processor.processBlock (audio, empty);
        CHECK (editor->getActivePlaylist() == 1);
    }

    CHECK (chain.getHeaderTitleText() == "FX CHAIN / KICK");
    CHECK (chain.getNumCards() == 1);

    // 10. No lower lane selector: no interactive control lives in the strip
    //     header, and that header is text that follows the clicked lane.
    const auto headerArea = chain.getLocalBounds().removeFromTop (36);
    bool interactiveInHeader = false;

    auto walk = [&] (auto&& self, juce::Component& parent) -> void
    {
        for (auto* child : parent.getChildren())
        {
            const auto isControl = dynamic_cast<juce::Button*> (child) != nullptr
                                   || dynamic_cast<juce::Slider*> (child) != nullptr
                                   || dynamic_cast<juce::ComboBox*> (child) != nullptr;

            if (isControl
                && chain.getLocalArea (child, child->getLocalBounds()).intersects (headerArea))
                interactiveInHeader = true;

            self (self, *child);
        }
    };

    walk (walk, chain);
    CHECK (! interactiveInHeader);
    CHECK (chain.getHeaderTitleText().startsWith ("FX CHAIN / "));

    // 11. Exactly one top lane carries the ownership cue, and it reads FX.
    int badgeCount = 0;
    int badgePlaylist = -1;

    for (int p = 0; p < store.getNumPlaylists(); ++p)
    {
        auto* lane = editor->getLaneForPlaylist (p);
        CHECK (lane != nullptr);

        if (lane != nullptr && lane->getFxOwnershipBadge().isNotEmpty())
        {
            ++badgeCount;
            badgePlaylist = p;
            CHECK (lane->getFxOwnershipBadge() == "FX");
        }
    }

    CHECK (badgeCount == 1);
    CHECK (badgePlaylist == editor->getActivePlaylist());

    // 12. Lane children sit in the footer and mixer rows, so none of them can
    //     swallow a click aimed at the header or the sample rows.
    auto* laneTwo = editor->getLaneForPlaylist (2);
    CHECK (laneTwo != nullptr);

    if (laneTwo != nullptr)
    {
        const auto surface = juce::Rectangle<int> (0, PlaylistLane::headerHeight,
                                                   laneTwo->getWidth(),
                                                   laneTwo->getHeight()
                                                       - PlaylistLane::headerHeight
                                                       - PlaylistLane::footerHeight
                                                       - PlaylistLane::mixHeight);
        bool childOverSurface = false;

        for (auto* child : laneTwo->getChildren())
            childOverSurface = childOverSurface || child->getBounds().intersects (surface);

        CHECK (! childOverSurface);
    }
}

void testEditorDeleteSelectedSampleShortcut (const juce::File& dir)
{
    ShooterAudioProcessor processor;
    auto& store = processor.getStore();

    auto first = makeWav (dir, "delete_first.wav", 48000.0, 400, 0.20f);
    auto middle = makeWav (dir, "delete_middle.wav", 48000.0, 420, 0.25f);
    auto last = makeWav (dir, "delete_last.wav", 48000.0, 440, 0.30f);
    auto other = makeWav (dir, "delete_other_lane.wav", 48000.0, 460, 0.35f);

    CHECK (first.existsAsFile());
    CHECK (middle.existsAsFile());
    CHECK (last.existsAsFile());
    CHECK (other.existsAsFile());

    CHECK (store.addFiles (0, juce::StringArray { first.getFullPathName(),
                                                  middle.getFullPathName(),
                                                  last.getFullPathName() }) == 3);
    CHECK (store.addFiles (1, juce::StringArray { other.getFullPathName() }) == 1);

    std::unique_ptr<juce::AudioProcessorEditor> owner;
    auto* editor = makeEditor (processor, owner, 1280, 860);
    CHECK (editor != nullptr);

    if (editor == nullptr)
        return;

    auto* lane = editor->getLaneForPlaylist (0);
    auto* otherLane = editor->getLaneForPlaylist (1);
    CHECK (lane != nullptr);
    CHECK (otherLane != nullptr);

    if (lane == nullptr || otherLane == nullptr)
        return;

    // The lane is a real keyboard focus target, and a click on a row selects it.
    CHECK (lane->getWantsKeyboardFocus());
    CHECK (lane->getMouseClickGrabsKeyboardFocus());

    // No selection: both keys are safe no-ops and neither playlist changes.
    CHECK (pressLaneKey (*editor, 0, juce::KeyPress::backspaceKey));
    CHECK (pressLaneKey (*editor, 0, juce::KeyPress::deleteKey));
    CHECK (store.getNumFiles (0) == 3);
    CHECK (store.getNumFiles (1) == 1);
    CHECK (componentTextContains (*lane, "CLEAR"));

    // Modified variants belong to the host; the handler declines them.
    CHECK (! pressLaneKey (*editor, 0, juce::KeyPress::deleteKey,
                           juce::ModifierKeys (juce::ModifierKeys::ctrlModifier)));
    CHECK (! pressLaneKey (*editor, 0, juce::KeyPress::backspaceKey,
                           juce::ModifierKeys (juce::ModifierKeys::shiftModifier)));
    CHECK (store.getNumFiles (0) == 3);

    // Backspace on the middle entry removes only that entry and clears the
    // selection, so a repeated key cannot slide onto the row that shifted up.
    CHECK (clickLane (*editor, 0, laneRowPoint (1)));
    CHECK (editor->isEntrySelected ({ 0, 1 }));
    CHECK (componentTextContains (editor->getSampleEditor(), "Backspace"));

    CHECK (pressLaneKey (*editor, 0, juce::KeyPress::backspaceKey));
    CHECK (store.getNumFiles (0) == 2);
    CHECK (store.getNumFiles (1) == 1);

    const auto* firstEntry = store.getEntry (0, 0);
    const auto* lastEntry = store.getEntry (0, 1);
    CHECK (firstEntry != nullptr && firstEntry->file == first);
    CHECK (lastEntry != nullptr && lastEntry->file == last);

    // References only: every audio file is still on disk, and the other lane
    // still owns its own row.
    CHECK (first.existsAsFile());
    CHECK (middle.existsAsFile());
    CHECK (last.existsAsFile());
    CHECK (other.existsAsFile());
    CHECK (store.getEntry (1, 0) != nullptr && store.getEntry (1, 0)->file == other);

    // Selection was cleared by the deletion: repeat presses delete nothing.
    CHECK (editor->isEntrySelected ({ 0, 0 }) == false);
    CHECK (editor->isEntrySelected ({ 0, 1 }) == false);
    CHECK (pressLaneKey (*editor, 0, juce::KeyPress::backspaceKey));
    CHECK (pressLaneKey (*editor, 0, juce::KeyPress::deleteKey));
    CHECK (store.getNumFiles (0) == 2);

    // Delete removes the clicked row and keeps the remaining order.
    CHECK (clickLane (*editor, 0, laneRowPoint (0)));
    CHECK (editor->isEntrySelected ({ 0, 0 }));
    CHECK (pressLaneKey (*editor, 0, juce::KeyPress::deleteKey));
    CHECK (store.getNumFiles (0) == 1);
    CHECK (store.getEntry (0, 0) != nullptr && store.getEntry (0, 0)->file == last);
    CHECK (first.existsAsFile());
    CHECK (store.getNumFiles (1) == 1);

    // Multi-selection is ambiguous: the shortcut is consumed as a safe no-op,
    // not turned into a bulk delete and not routed to Clear.
    auto fourth = makeWav (dir, "delete_fourth.wav", 48000.0, 480, 0.20f);
    auto fifth = makeWav (dir, "delete_fifth.wav", 48000.0, 500, 0.22f);
    CHECK (fourth.existsAsFile() && fifth.existsAsFile());
    CHECK (store.addFiles (0, juce::StringArray { fourth.getFullPathName(),
                                                  fifth.getFullPathName() }) == 2);
    CHECK (store.getNumFiles (0) == 3);

    CHECK (clickLane (*editor, 0, laneRowPoint (0)));
    CHECK (clickLane (*editor, 0, laneRowPoint (1),
                      juce::ModifierKeys (juce::ModifierKeys::ctrlModifier)));
    CHECK (editor->isEntrySelected ({ 0, 0 }));
    CHECK (editor->isEntrySelected ({ 0, 1 }));

    CHECK (pressLaneKey (*editor, 0, juce::KeyPress::backspaceKey));
    CHECK (store.getNumFiles (0) == 3);
    CHECK (editor->isEntrySelected ({ 0, 0 }));
    CHECK (editor->isEntrySelected ({ 0, 1 }));

    // A selection that belongs to another lane is not deleted by this lane.
    CHECK (clickLane (*editor, 1, laneRowPoint (0)));
    CHECK (editor->isEntrySelected ({ 1, 0 }));
    CHECK (clickLane (*editor, 0, laneHeaderPoint()));
    CHECK (pressLaneKey (*editor, 0, juce::KeyPress::deleteKey));
    CHECK (store.getNumFiles (1) == 1);
    CHECK (store.getNumFiles (0) == 3);
    CHECK (store.getEntry (1, 0) != nullptr && store.getEntry (1, 0)->file == other);
    // Structural edits can rebuild the lanes; inspect the current component.
    auto* currentLane = editor->getLaneForPlaylist (0);
    CHECK (currentLane != nullptr && componentTextContains (*currentLane, "CLEAR"));
}

void testEditorActiveLaneSurvivesDeletion()
{
    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    const auto first = store.addCustomPlaylist ("CustomA");
    const auto second = store.addCustomPlaylist ("CustomB");

    std::unique_ptr<juce::AudioProcessorEditor> owner;
    auto* editor = makeEditor (processor, owner, 1280, 860);
    CHECK (editor != nullptr);

    if (editor == nullptr || first < 0 || second < 0)
        return;

    CHECK (clickLane (*editor, second, laneHeaderPoint()));
    const auto trackedLaneId = store.getLaneId (second);
    CHECK (editor->getActiveLaneId() == trackedLaneId);
    CHECK (store.getPlaylistName (editor->getActivePlaylist()) == "CustomB");
    CHECK (editor->getFxChain().getHeaderTitleText() == "FX CHAIN / CUSTOMB");

    // Deleting an earlier lane shifts rows down: the strip must follow the lane
    // id, not the row index.
    CHECK (store.removePlaylist (first));
    CHECK (editor->getActiveLaneId() == trackedLaneId);
    CHECK (store.getPlaylistName (editor->getActivePlaylist()) == "CustomB");
    CHECK (editor->getActivePlaylist() == second - 1);
    CHECK (editor->getFxChain().getHeaderTitleText() == "FX CHAIN / CUSTOMB");

    // Deleting the edited lane itself falls back to lane 0 explicitly, and the
    // header names that lane so the fallback is visible rather than silent.
    CHECK (store.removePlaylist (editor->getActivePlaylist()));
    CHECK (editor->getActivePlaylist() == 0);
    CHECK (editor->getActiveLaneId() == store.getLaneId (0));
    CHECK (editor->getFxChain().getHeaderTitleText() == "FX CHAIN / TRANSIENT");
    CHECK (editor->getFxChain().getNumCards() == store.getNumFxSlots (0));
}

void testEditorPresetLoadNeverSilentlyRetargets (const juce::File& dir)
{
    const auto presetRoot = dir.getChildFile ("EditorPresetLibrary");

    ShooterAudioProcessor source;
    source.getStore().addFxSlot (0, EffectType::saturation);

    PresetLibrary library (presetRoot);
    CHECK (library.save ("User", "DefaultsOnly", source.createPresetState()).wasOk());
    const auto presets = library.scan();
    CHECK (presets.size() == 1);

    ShooterAudioProcessor target;
    target.getPresetLibrary().setRootDirectory (presetRoot);
    const auto scratch = target.getStore().addCustomPlaylist ("Scratch");
    CHECK (scratch == 4);

    std::unique_ptr<juce::AudioProcessorEditor> owner;
    auto* editor = makeEditor (target, owner, 1280, 860);
    CHECK (editor != nullptr);

    if (editor == nullptr || presets.isEmpty())
    {
        presetRoot.deleteRecursively();
        return;
    }

    CHECK (clickLane (*editor, scratch, laneHeaderPoint()));
    CHECK (editor->getActiveLaneId() == target.getStore().getLaneId (scratch));
    CHECK (editor->getFxChain().getHeaderTitleText() == "FX CHAIN / SCRATCH");

    CHECK (target.loadPreset (presets[0].file).wasOk());

    // The preset only has the four default lanes; the edited custom lane is
    // gone, so the editor must show lane 0 rather than keep a stale row index.
    CHECK (target.getStore().getNumPlaylists() == 4);
    CHECK (editor->getActivePlaylist() == 0);
    CHECK (editor->getActiveLaneId() == target.getStore().getLaneId (0));
    CHECK (editor->getFxChain().getHeaderTitleText() == "FX CHAIN / TRANSIENT");
    CHECK (editor->getFxChain().getNumCards() == target.getStore().getNumFxSlots (0));
    CHECK (editor->getFxChain().getNumCards() == 1);

    presetRoot.deleteRecursively();
}

void testEditorNextTransientButton (const juce::File& dir)
{
    constexpr double sampleRate = 48000.0;
    constexpr int frames = 48000;
    constexpr int strongFrame = 6000;
    constexpr int mediumFrame = 18000;
    constexpr int weakFrame = 30000;

    auto file = makeTransientWav (dir, "button_transient.wav", sampleRate, frames, 1,
                                  { { strongFrame, 0.8f },
                                    { mediumFrame, 0.005f },
                                    { weakFrame, 0.0008f } });
    auto other = makeTransientWav (dir, "button_other.wav", sampleRate, frames, 1,
                                   { { 12000, 0.5f } });
    CHECK (file.existsAsFile());
    CHECK (other.existsAsFile());

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    CHECK (store.addFiles (0, juce::StringArray { file.getFullPathName() }) == 1);
    CHECK (store.addFiles (1, juce::StringArray { other.getFullPathName() }) == 1);

    // A legacy invert flag stays set while the control is no longer shown.
    CHECK (store.applyEdit ({ { 0, 0 } }, EditField::Invert, 1.0));

    std::unique_ptr<juce::AudioProcessorEditor> owner;
    auto* editor = makeEditor (processor, owner, 1280, 860);
    CHECK (editor != nullptr);

    if (editor == nullptr)
        return;

    auto& panel = editor->getSampleEditor();
    auto& button = panel.getNextTransientButton();
    auto& knob = panel.getTransientSensitivitySlider();
    auto& valueLabel = panel.getTransientSensitivityValueLabel();
    auto& title = panel.getTransientTitleLabel();

    CHECK (button.getButtonText() == "NEXT");
    CHECK (title.getText() == "NEXT TRANSIENT");
    CHECK (knob.getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag);
    CHECK_NEAR ((float) knob.getValue(), 0.5f, 1.0e-6f);
    CHECK_NEAR ((float) knob.getDoubleClickReturnValue(), 0.5f, 1.0e-6f);
    CHECK (knob.getName() == "Transient sensitivity");
    CHECK (knob.getTooltip().containsIgnoreCase ("sensitivity"));
    CHECK (button.getTooltip().containsIgnoreCase ("START"));
    CHECK (valueLabel.getText() == "SENSITIVITY 50%");
    CHECK (knob.isEnabled());

    // The polarity control is gone; Reverse and Swap are untouched.
    CHECK (! componentTextContains (panel, "POLARITY"));
    CHECK (! componentTextContains (panel, "INVERTED"));
    CHECK (componentTextContains (panel, "REVERSE"));
    CHECK (componentTextContains (panel, "L/R"));

    // No selection: the edit button is disabled but the tool setting remains.
    CHECK (! button.isEnabled());

    // Ambiguous multi-selection: disabled, and a stale click is a no-op.
    editor->selectEntriesForSnapshot ({ { 0, 0 }, { 1, 0 } });
    CHECK (! button.isEnabled());

    const auto beforeStaleClick = store.getEntry (0, 0)->edit.start;
    button.onClick();
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start, (float) beforeStaleClick, 1.0e-6f);
    CHECK_NEAR ((float) store.getEntry (1, 0)->edit.start, 0.0f, 1.0e-6f);

    // Single selection: enabled.
    editor->selectEntriesForSnapshot ({ { 0, 0 } });
    CHECK (button.isEnabled());

    // Moving the knob alone must not edit Start, publish playback state or run
    // an analysis. Only the button path may do that.
    const auto startBeforeKnob = store.getEntry (0, 0)->edit.start;
    const auto publishedTrimBeforeKnob = store.getEntry (0, 0)->item.trimStart;
    const auto analysesBeforeKnob = store.getTransientAnalysisCount();

    knob.setValue (1.0, juce::sendNotificationSync);
    knob.setValue (0.0, juce::sendNotificationSync);
    knob.setValue (0.25, juce::sendNotificationSync);

    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start, (float) startBeforeKnob, 1.0e-6f);
    CHECK_NEAR ((float) store.getEntry (0, 0)->item.trimStart,
                (float) publishedTrimBeforeKnob, 1.0e-6f);
    CHECK (store.getTransientAnalysisCount() == analysesBeforeKnob);
    CHECK (valueLabel.getText() == "SENSITIVITY 25%");

    // Double-click reset returns the knob to the middle default.
    knob.setValue (0.9, juce::sendNotificationSync);
    knob.mouseDoubleClick (makeClickEvent (knob, knob.getLocalBounds().getCentre(), {}));
    CHECK_NEAR ((float) knob.getValue(), 0.5f, 1.0e-6f);
    CHECK (valueLabel.getText() == "SENSITIVITY 50%");

    // Low sensitivity through the real slider/button path: only the strong hit.
    knob.setValue (0.0, juce::sendNotificationSync);
    button.onClick();
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start,
                (float) strongFrame / (float) frames, 1.0e-4f);

    const auto atLow = store.getEntry (0, 0)->edit.start;
    button.onClick();
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start, (float) atLow, 1.0e-6f);
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.end, 1.0f, 1.0e-6f);

    // Default: strong then medium, then a no-op.
    CHECK (store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, 0.0));
    knob.setValue (0.5, juce::sendNotificationSync);
    button.onClick();
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start,
                (float) strongFrame / (float) frames, 1.0e-4f);
    button.onClick();
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start,
                (float) mediumFrame / (float) frames, 1.0e-4f);

    const auto atDefault = store.getEntry (0, 0)->edit.start;
    button.onClick();
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start, (float) atDefault, 1.0e-6f);

    // High: all three detected attacks, then a no-op.
    CHECK (store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, 0.0));
    knob.setValue (1.0, juce::sendNotificationSync);
    button.onClick();
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start,
                (float) strongFrame / (float) frames, 1.0e-4f);
    button.onClick();
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start,
                (float) mediumFrame / (float) frames, 1.0e-4f);
    button.onClick();
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start,
                (float) weakFrame / (float) frames, 1.0e-4f);

    const auto atHigh = store.getEntry (0, 0)->edit.start;
    button.onClick();
    CHECK_NEAR ((float) store.getEntry (0, 0)->edit.start, (float) atHigh, 1.0e-6f);

    // Only Start moved; the legacy invert flag, reverse, swap and End survive.
    const auto* entry = store.getEntry (0, 0);
    CHECK (entry != nullptr);

    if (entry != nullptr)
    {
        CHECK (entry->edit.invert);
        CHECK (! entry->edit.reverse);
        CHECK (! entry->edit.swapChannels);
        CHECK_NEAR ((float) entry->edit.end, 1.0f, 1.0e-6f);
        CHECK (entry->item.invert);
    }

    // Missing sample: disabled.
    const auto missingPath = dir.getChildFile ("button_missing.wav").getFullPathName();
    CHECK (store.addFiles (3, juce::StringArray { missingPath }) == 1);
    editor->selectEntriesForSnapshot ({ { 3, 0 } });
    CHECK (! button.isEnabled());

    // Bounds at both supported editor sizes: everything stays inside the
    // sample editor, the knob is adjacent to the button, and no control
    // overlaps another.
    const int sizes[][2] = { { 1280, 860 }, { 1120, 800 } };

    for (const auto& size : sizes)
    {
        owner->setSize (size[0], size[1]);

        const auto panelLocal = panel.getLocalBounds();
        const auto buttonBounds = button.getBounds();
        const auto knobBounds = knob.getBounds();
        const auto valueBounds = valueLabel.getBounds();
        const auto titleBounds = title.getBounds();

        CHECK (panelLocal.contains (buttonBounds));
        CHECK (panelLocal.contains (knobBounds));
        CHECK (panelLocal.contains (valueBounds));
        CHECK (panelLocal.contains (titleBounds));

        CHECK (! buttonBounds.intersects (knobBounds));
        CHECK (! buttonBounds.intersects (valueBounds));
        CHECK (! knobBounds.intersects (valueBounds));
        CHECK (! titleBounds.intersects (knobBounds));

        const auto gap = knobBounds.getX() - buttonBounds.getRight();
        CHECK (gap >= 0 && gap <= 12);
        CHECK (buttonBounds.getWidth() >= 60);
        CHECK (buttonBounds.getHeight() >= 18);
        CHECK (knobBounds.getWidth() >= 20);
        CHECK (knobBounds.getHeight() >= 20);
        CHECK (valueBounds.getWidth() >= 100);
        CHECK (valueBounds.getHeight() >= 10);
    }
}

void testLegacyInvertStateWithoutPolarityUi (const juce::File& dir)
{
    constexpr double sampleRate = 48000.0;
    constexpr int frames = 48000;

    auto file = makeTransientWav (dir, "legacy_invert.wav", sampleRate, frames, 1,
                                  { { 6000, 0.8f } });
    CHECK (file.existsAsFile());

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();

    // A version-3 project tree written by an earlier build: the editor showed a
    // POLARITY toggle, so the state may contain invert="1".
    juce::ValueTree root ("PLAYLISTS");
    root.setProperty ("version", 3, nullptr);
    root.setProperty ("count", 4, nullptr);

    juce::ValueTree list ("PLAYLIST");
    list.setProperty ("index", 0, nullptr);
    list.setProperty ("name", "Transient", nullptr);
    list.setProperty ("custom", 0, nullptr);
    list.setProperty ("laneId", 0, nullptr);
    list.setProperty ("volumeDb", 0.0, nullptr);
    list.setProperty ("pan", 0.0, nullptr);

    juce::ValueTree fileNode ("FILE");
    fileNode.setProperty ("path", file.getFullPathName(), nullptr);
    fileNode.setProperty ("start", 0.0, nullptr);
    fileNode.setProperty ("end", 1.0, nullptr);
    fileNode.setProperty ("invert", 1, nullptr);
    list.addChild (fileNode, -1, nullptr);
    root.addChild (list, -1, nullptr);

    CHECK (store.restoreState (root));

    const auto* entry = store.getEntry (0, 0);
    CHECK (entry != nullptr);

    if (entry != nullptr)
    {
        CHECK (entry->edit.invert);
        CHECK (entry->item.invert);
        CHECK (! entry->edit.reverse);
        CHECK (! entry->edit.swapChannels);
    }

    // The Next Transient edit must not clear the persisted/DSP invert flag.
    double nextStart = 0.0;
    CHECK (store.findNextTransientStart ({ 0, 0 }, 0.5, nextStart));
    CHECK (store.applyEdit ({ { 0, 0 } }, EditField::TrimStart, nextStart));

    const auto* afterEdit = store.getEntry (0, 0);
    CHECK (afterEdit != nullptr);

    if (afterEdit != nullptr)
    {
        CHECK (afterEdit->edit.invert);
        CHECK (afterEdit->item.invert);
    }

    // Processor state round-trip keeps the legacy flag.
    juce::MemoryBlock block;
    processor.getStateInformation (block);

    ShooterAudioProcessor restored;
    restored.setStateInformation (block.getData(), (int) block.getSize());

    const auto* restoredEntry = restored.getStore().getEntry (0, 0);
    CHECK (restoredEntry != nullptr);

    if (restoredEntry != nullptr)
    {
        CHECK (restoredEntry->edit.invert);
        CHECK (restoredEntry->item.invert);
    }

    // The editor no longer offers polarity, but Reverse and L/R swap remain.
    std::unique_ptr<juce::AudioProcessorEditor> owner;
    auto* editor = makeEditor (processor, owner, 1280, 860);
    CHECK (editor != nullptr);

    if (editor != nullptr)
    {
        auto& panel = editor->getSampleEditor();
        CHECK (! componentTextContains (panel, "POLARITY"));
        CHECK (! componentTextContains (panel, "INVERTED"));
        CHECK (componentTextContains (panel, "REVERSE"));
        CHECK (componentTextContains (panel, "L/R"));
    }
}

//==============================================================================
// 0.3.6 native design regressions: selection must remain legible without
// colour, and the sample island must keep its geometry through single, multiple
// and single selections at both supported editor widths.

void testEditorSelectionCuesAtTwoWidths (const juce::File& dir)
{
    auto a = makeWav (dir, "cue_lane_a.wav", 48000.0, 24000, 0.5f);
    auto b = makeWav (dir, "cue_lane_b.wav", 48000.0, 18000, 0.4f);
    CHECK (a.existsAsFile());
    CHECK (b.existsAsFile());

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    CHECK (store.addFiles (0, juce::StringArray { a.getFullPathName() }) == 1);
    CHECK (store.addFiles (1, juce::StringArray { b.getFullPathName() }) == 1);
    store.addFxSlot (0, EffectType::transientShaper);
    store.addFxSlot (1, EffectType::saturation);

    std::unique_ptr<juce::AudioProcessorEditor> owner;
    auto* editor = makeEditor (processor, owner, 1280, 860);
    CHECK (editor != nullptr);

    if (editor == nullptr)
        return;

    const int sizes[][2] = { { 1280, 860 }, { 1120, 800 } };

    for (const auto& size : sizes)
    {
        owner->setSize (size[0], size[1]);

        CHECK (clickLane (*editor, 0, laneHeaderPoint()));
        CHECK (editor->getActivePlaylist() == 0);
        CHECK (clickLane (*editor, 0, laneRowPoint (0)));
        CHECK (editor->isEntrySelected ({ 0, 0 }));

        auto* lane0 = editor->getLaneForPlaylist (0);
        auto* lane1 = editor->getLaneForPlaylist (1);
        CHECK (lane0 != nullptr);
        CHECK (lane1 != nullptr);

        if (lane0 != nullptr && lane1 != nullptr)
        {
            // A selected row replaces its waveform glyph with a text marker.
            CHECK (lane0->getRowLeadingGlyph (0) == ">");
            CHECK (lane1->getRowLeadingGlyph (0) == "wave");
            CHECK (lane0->getFxOwnershipBadge() == "FX");
            CHECK (lane1->getFxOwnershipBadge().isEmpty());
        }

        const auto ctrl = juce::ModifierKeys (juce::ModifierKeys::ctrlModifier);
        CHECK (clickLane (*editor, 1, laneRowPoint (0), ctrl));
        CHECK (editor->isEntrySelected ({ 0, 0 }));
        CHECK (editor->isEntrySelected ({ 1, 0 }));

        if (lane0 != nullptr && lane1 != nullptr)
        {
            CHECK (lane0->getRowLeadingGlyph (0) == ">");
            CHECK (lane1->getRowLeadingGlyph (0) == ">");
        }

        CHECK (clickLane (*editor, 0, laneRowPoint (0)));
        CHECK (editor->isEntrySelected ({ 0, 0 }));
        CHECK (! editor->isEntrySelected ({ 1, 0 }));
    }
}

void testEditorDesignLayoutAtTwoWidths (const juce::File& dir)
{
    auto a = makeWav (dir, "layout_lane_a.wav", 48000.0, 24000, 0.5f);
    auto b = makeWav (dir, "layout_lane_b.wav", 48000.0, 16000, 0.4f);
    CHECK (a.existsAsFile());
    CHECK (b.existsAsFile());

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    CHECK (store.addFiles (0, juce::StringArray { a.getFullPathName() }) == 1);
    CHECK (store.addFiles (1, juce::StringArray { b.getFullPathName() }) == 1);
    store.addFxSlot (0, EffectType::transientShaper);
    store.addFxSlot (0, EffectType::disperser);
    store.addFxSlot (0, EffectType::eq3);
    store.addFxSlot (0, EffectType::saturation);

    std::unique_ptr<juce::AudioProcessorEditor> owner;
    auto* editor = makeEditor (processor, owner, 1280, 860);
    CHECK (editor != nullptr);

    if (editor == nullptr)
        return;

    auto& panel = editor->getSampleEditor();
    auto& waveform = panel.getWaveform();
    const int sizes[][2] = { { 1280, 860 }, { 1120, 800 } };

    for (const auto& size : sizes)
    {
        owner->setSize (size[0], size[1]);

        const auto playlist = editor->getPlaylistAreaBounds();
        const auto context = editor->getContextBounds();
        const auto sample = editor->getSampleEditorBounds();
        const auto cadence = editor->getCadenceBounds();
        const auto strip = editor->getFxChainBounds();
        const auto footer = editor->getFooterBounds();

        // Zone order and the sample/cadence split.
        CHECK (playlist.getBottom() <= context.getY());
        CHECK (context.getBottom() <= sample.getY());
        CHECK (sample.getRight() <= cadence.getX());
        CHECK (sample.getY() == cadence.getY());
        CHECK (sample.getBottom() == cadence.getBottom());
        CHECK (sample.getWidth() > cadence.getWidth() * 2);
        CHECK (sample.getBottom() <= strip.getY());
        CHECK (strip.getBottom() <= footer.getY());
        CHECK (playlist.getHeight() >= 180);
        CHECK (sample.getHeight() >= 160);
        CHECK (strip.getHeight() >= 230);
        CHECK (cadence.getWidth() >= 150);

        // Single selection: real trim handles and a readable adjacent ruler.
        editor->selectEntriesForSnapshot ({ { 0, 0 } });
        const auto singleEditor = editor->getSampleEditorBounds();
        const auto singlePlot = waveform.getPlotBounds();
        const auto singleRuler = waveform.getRulerBounds();
        CHECK (waveform.getVisibleTrimHandleCount() == 2);
        CHECK (waveform.getMultiRowCount() == 0);
        CHECK (waveform.getRulerLabelCount() == 5);
        CHECK (singleRuler.getY() - singlePlot.getBottom() >= 0);
        CHECK (singleRuler.getY() - singlePlot.getBottom() <= 8);
        CHECK (panel.getSelectionLabel().getText().contains ("layout_lane_a.wav"));

        // Multiple selection: stacked waveforms, same geometry, no handles,
        // no file names and no summary line removed by a748cf7.
        editor->selectEntriesForSnapshot ({ { 0, 0 }, { 1, 0 } });
        CHECK (editor->getSampleEditorBounds() == singleEditor);
        CHECK (waveform.getPlotBounds() == singlePlot);
        CHECK (waveform.getVisibleTrimHandleCount() == 0);
        CHECK (waveform.getMultiRowCount() == 2);
        CHECK (waveform.getRulerLabelCount() == 5);
        CHECK (waveform.getRulerBounds().getY() - waveform.getPlotBounds().getBottom() >= 0);
        CHECK (waveform.getRulerBounds().getY() - waveform.getPlotBounds().getBottom() <= 8);
        CHECK (! panel.getSelectionLabel().getText().contains ("layout_lane_a.wav"));
        CHECK (! componentTextContains (panel, "MIXED:"));
        CHECK (! componentTextContains (panel, "common scale"));

        // Back to one: the exact same plot returns and grabs are offered again.
        editor->selectEntriesForSnapshot ({ { 0, 0 } });
        CHECK (editor->getSampleEditorBounds() == singleEditor);
        CHECK (waveform.getPlotBounds() == singlePlot);
        CHECK (waveform.getVisibleTrimHandleCount() == 2);
    }
}

} // namespace

juce::String kitSignature (const juce::ValueTree& preset)
{
    juce::String signature;

    for (const auto& child : preset)
        if (child.hasType ("PARAMETERS") || child.hasType ("PLAYLISTS"))
            if (auto xml = child.createXml())
                signature += xml->toString();

    return signature;
}

juce::File fileForId (const PresetLibrary& library, const juce::String& id)
{
    for (const auto& preset : library.scan())
        if (preset.id == id)
            return preset.file;

    return {};
}

bool infoForId (const PresetLibrary& library, const juce::String& id, PresetInfo& info)
{
    for (const auto& preset : library.scan())
        if (preset.id == id)
        {
            info = preset;
            return true;
        }

    return false;
}

juce::ValueTree makePresetBrowserKit (const juce::File& dir, double rateHz = 12.0)
{
    auto hit = makeWav (dir, "pb_hit.wav", 48000.0, 240, 0.3f, 2);
    auto body = makeWav (dir, "pb_body.wav", 48000.0, 320, 0.12f, 1);
    CHECK (hit.existsAsFile() && body.existsAsFile());

    ShooterAudioProcessor processor;
    auto& store = processor.getStore();
    store.addFiles (0, juce::StringArray { hit.getFullPathName() });
    store.addFiles (1, juce::StringArray { body.getFullPathName() });
    store.applyEdit ({ { 0, 0 } }, EditField::Tune, 4.0);
    store.applyEdit ({ { 0, 0 } }, EditField::Level, -3.0);
    store.setPlaylistVolume (1, -3.5f);
    store.setPlaylistPan (1, 0.25f);
    store.addFxSlot (1, EffectType::saturation);

    if (auto* slot = store.getFxSlot (1, 0))
        store.setFxParam (1, slot->id, 0, 60.0f);

    auto* rate = processor.getValueTreeState().getParameter (ShooterAudioProcessor::rateId);
    rate->setValueNotifyingHost (rate->convertTo0to1 ((float) rateHz));

    return processor.createPresetState();
}

void testPresetBrowserLibraryOperations()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("ShooterVST-preset-browser-"
                                        + juce::String::toHexString (juce::Time::currentTimeMillis()));
    dir.createDirectory();

    const auto root = dir.getChildFile ("Library");
    PresetLibrary library (root);
    const auto creations = juce::String ("Cr")
        + juce::String::charToString ((juce::juce_wchar) 0x00e9) + "ations";

    // Empty onboarding: the synthetic root collection exists, nothing else.
    auto collections = library.listCollections();
    CHECK (collections.size() == 1);
    CHECK (collections[0].id == "root" && collections[0].presetCount == 0);

    // Empty collections are real and listed.
    auto empty = library.createCollection ("Empty Folder");
    CHECK (empty.ok && empty.id == "folder:Empty Folder");
    CHECK (root.getChildFile ("Empty Folder").isDirectory());
    CHECK (library.createCollection ("Empty Folder").error == PresetError::collision);
    CHECK (library.createCollection ("CON").error == PresetError::reservedName);
    CHECK (library.createCollection ("../Escape").error == PresetError::invalidName);
    CHECK (! dir.getChildFile ("Escape").exists());
    CHECK (library.createCollection (creations).ok);
    CHECK (root.getChildFile (creations).isDirectory());

    collections = library.listCollections();
    CHECK (collections.size() == 3);
    CHECK (collections[0].id == "root");
    CHECK (collections[1].name == creations || collections[2].name == creations);

    const auto kit = makePresetBrowserKit (dir);
    const auto signature = kitSignature (kit);
    CHECK (! signature.isEmpty());

    auto saved = library.saveAs ("folder:Empty Folder", "Heavy Hit", kit, false);
    CHECK (saved.ok);
    CHECK (saved.id.startsWith ("folder:Empty Folder/"));
    CHECK (saved.collection == "Empty Folder");

    auto sourceFile = fileForId (library, saved.id);
    CHECK (sourceFile.existsAsFile());
    const auto sourceText = sourceFile.loadFileAsString();
    CHECK (sourceText.isNotEmpty());

    // Existing names are reported, never overwritten silently.
    const auto collision = library.saveAs ("folder:Empty Folder", "Heavy Hit", kit, false);
    CHECK (collision.error == PresetError::collision);
    CHECK (library.scan().size() == 1);
    CHECK (sourceFile.loadFileAsString() == sourceText);

    // Strict names: trailing spaces, separators and reserved names are refused.
    CHECK (library.saveAs ("folder:Empty Folder", "Heavy Hit ", kit, false).error
           == PresetError::invalidName);
    CHECK (library.saveAs ("folder:Empty Folder", "Bad/Name", kit, false).error
           == PresetError::invalidName);
    CHECK (library.saveAs ("folder:..", "Escape", kit, false).error == PresetError::invalidId);
    CHECK (library.saveAs ("root", "../Escape", kit, false).error == PresetError::invalidName);

    // Explicit overwrite is allowed; the file count does not grow.
    auto overwriteKit = makePresetBrowserKit (dir, 18.0);
    auto overwritten = library.saveAs ("folder:Empty Folder", "Heavy Hit", overwriteKit, true);
    CHECK (overwritten.ok && overwritten.id == saved.id);
    CHECK (library.scan().size() == 1);
    CHECK (sourceFile.loadFileAsString() != sourceText);

    // Restore the original for the rest of the scenario.
    CHECK (library.saveAs ("folder:Empty Folder", "Heavy Hit", kit, true).ok);

    // Root-level legacy files are the Unfiled collection and use a distinct id.
    auto loose = library.saveAs ("root", "Loose Kit", kit, false);
    CHECK (loose.ok && loose.id == "root:Loose Kit.shkpreset");
    CHECK (root.getChildFile ("Loose Kit.shkpreset").existsAsFile());
    CHECK (library.listCollections()[0].presetCount == 1);

    PresetInfo looseInfo;
    CHECK (infoForId (library, loose.id, looseInfo));
    CHECK (looseInfo.collection == "Unfiled" && looseInfo.isRootLevel);

    // Duplicate: complete kit and deterministic safe names, no overwrite.
    auto copy1 = library.duplicate (saved.id);
    CHECK (copy1.ok && copy1.name == "Heavy Hit Copy");
    CHECK (copy1.id != saved.id);
    CHECK (library.scan().size() == 3);

    auto copy2 = library.duplicate (saved.id);
    CHECK (copy2.ok && copy2.name == "Heavy Hit Copy 2");
    CHECK (library.scan().size() == 4);

    juce::ValueTree originalTree, copyTree;
    CHECK (library.load (sourceFile, originalTree).wasOk());
    CHECK (library.load (fileForId (library, copy1.id), copyTree).wasOk());
    CHECK (kitSignature (originalTree) == kitSignature (copyTree));
    CHECK (sourceFile.loadFileAsString() == sourceText);

    // Rename keeps the kit and reports a collision instead of replacing.
    auto renamed = library.rename (saved.id, "Heavy Impact");
    CHECK (renamed.ok && renamed.name == "Heavy Impact");
    CHECK (! sourceFile.existsAsFile());
    CHECK (fileForId (library, renamed.id).existsAsFile());

    auto renameCollision = library.rename (copy1.id, "Heavy Impact");
    CHECK (renameCollision.error == PresetError::collision);
    CHECK (fileForId (library, copy1.id).existsAsFile());
    CHECK (fileForId (library, renamed.id).existsAsFile());

    // Move between collections changes identity but preserves kit and metadata.
    auto moved = library.move (renamed.id, "folder:" + creations);
    CHECK (moved.ok);
    CHECK (moved.collection == creations);
    CHECK (moved.id != renamed.id);
    CHECK (! fileForId (library, renamed.id).existsAsFile());
    CHECK (fileForId (library, moved.id).existsAsFile());

    // Duplicate names in different collections are distinct, addressable rows.
    auto sameNameOther = library.saveAs ("folder:Empty Folder", "Heavy Impact", kit, false);
    CHECK (sameNameOther.ok);
    CHECK (sameNameOther.id != moved.id);
    CHECK (fileForId (library, sameNameOther.id).existsAsFile());

    juce::Array<PresetInfo> heavyImpact;
    for (const auto& preset : library.scan())
        if (preset.name == "Heavy Impact")
            heavyImpact.add (preset);

    CHECK (heavyImpact.size() == 2);
    CHECK (heavyImpact[0].collection != heavyImpact[1].collection);

    // Moving onto an existing name is refused and preserves both files.
    auto moveCollision = library.move (sameNameOther.id, "folder:" + creations);
    CHECK (moveCollision.error == PresetError::collision);
    CHECK (fileForId (library, sameNameOther.id).existsAsFile());
    CHECK (fileForId (library, moved.id).existsAsFile());

    // Metadata is persisted beside the kit and does not touch audio references.
    auto beforeMetadataTree = juce::ValueTree();
    CHECK (library.load (fileForId (library, moved.id), beforeMetadataTree).wasOk());
    const auto beforeSignature = kitSignature (beforeMetadataTree);

    PresetMetadata metadata;
    metadata.tags.add ("impact");
    metadata.tags.add ("Metal");
    metadata.tags.add ("impact");
    metadata.favorite = true;
    metadata.author = "Arthur";
    metadata.description = "Fixture metadata, not user content.";

    const auto metaResult = library.updateMetadata (moved.id, metadata);
    CHECK (metaResult.ok);

    PresetLibrary reopened (root);
    PresetInfo metaInfo;
    CHECK (infoForId (reopened, moved.id, metaInfo));
    CHECK (metaInfo.favorite);
    CHECK (metaInfo.tags.size() == 2);
    CHECK (metaInfo.tags[0] == "impact" && metaInfo.tags[1] == "Metal");
    CHECK (metaInfo.author == "Arthur");
    CHECK (metaInfo.description.startsWith ("Fixture metadata"));

    juce::ValueTree afterMetadataTree;
    CHECK (reopened.load (fileForId (reopened, moved.id), afterMetadataTree).wasOk());
    CHECK (kitSignature (afterMetadataTree) == beforeSignature);

    const auto metadataFile = fileForId (reopened, moved.id);
    const auto metadataText = metadataFile.loadFileAsString();

    PresetMetadata tooMany;
    for (int i = 0; i < 9; ++i)
        tooMany.tags.add ("tag" + juce::String (i));
    CHECK (reopened.updateMetadata (moved.id, tooMany).error == PresetError::invalidName);
    CHECK (metadataFile.loadFileAsString() == metadataText);

    PresetMetadata badTag;
    badTag.tags.add ("bad/tag");
    CHECK (reopened.updateMetadata (moved.id, badTag).error == PresetError::invalidName);
    CHECK (metadataFile.loadFileAsString() == metadataText);

    // Offset is part of the kit tree and survives duplicate, move, rename and
    // metadata edits. The bridge/audio backend supplies the actual values.
    auto offsetKit = kit.createCopy();
    if (auto lists = offsetKit.getChildWithName ("PLAYLISTS"); lists.isValid())
        if (auto firstLane = lists.getChild (0); firstLane.isValid())
            firstLane.setProperty ("offsetMs", 1500.0, nullptr);

    auto offsetSaved = library.saveAs ("folder:Empty Folder", "Offset Kit", offsetKit, false);
    CHECK (offsetSaved.ok);

    auto offsetCopy = library.duplicate (offsetSaved.id);
    CHECK (offsetCopy.ok);

    juce::ValueTree offsetTree;
    CHECK (library.load (fileForId (library, offsetCopy.id), offsetTree).wasOk());
    CHECK ((double) offsetTree.getChildWithName ("PLAYLISTS").getChild (0)
               .getProperty ("offsetMs", 0.0) == 1500.0);

    auto offsetMoved = library.move (offsetCopy.id, "root");
    CHECK (offsetMoved.ok);
    auto offsetRenamed = library.rename (offsetMoved.id, "Offset Renamed");
    CHECK (offsetRenamed.ok);
    CHECK (library.updateMetadata (offsetRenamed.id, metadata).ok);
    CHECK (library.load (fileForId (library, offsetRenamed.id), offsetTree).wasOk());
    CHECK ((double) offsetTree.getChildWithName ("PLAYLISTS").getChild (0)
               .getProperty ("offsetMs", 0.0) == 1500.0);

    auto badOffset = offsetKit.createCopy();
    if (auto lists = badOffset.getChildWithName ("PLAYLISTS"); lists.isValid())
        if (auto firstLane = lists.getChild (0); firstLane.isValid())
            firstLane.setProperty ("offsetMs", 3001.0, nullptr);

    juce::String offsetError;
    CHECK (! PresetLibrary::validate (badOffset, offsetError));
    CHECK (offsetError.contains ("offset"));
    CHECK (library.saveAs ("folder:Empty Folder", "Bad Offset", badOffset, false).error
           == PresetError::invalidPreset);

    // Empty collection remains listed after its last preset moves out.
    auto tempCollection = library.createCollection ("Temp");
    CHECK (tempCollection.ok);
    CHECK (library.createCollection ("Temp 2").ok);
    CHECK (library.renameCollection ("folder:Temp 2", "Temp").error == PresetError::collision);
    CHECK (root.getChildFile ("Temp 2").isDirectory());
    auto tempPreset = library.saveAs ("folder:Temp", "Temporary", kit, false);
    CHECK (tempPreset.ok);
    CHECK (library.move (tempPreset.id, "root").ok);

    bool tempStillListed = false;
    for (const auto& collection : library.listCollections())
        if (collection.id == "folder:Temp")
        {
            tempStillListed = true;
            CHECK (collection.presetCount == 0);
        }
    CHECK (tempStillListed);

    // Rename an empty collection and verify it still exists under the new name.
    auto renamedCollection = library.renameCollection ("folder:Temp", "Temp Renamed");
    CHECK (renamedCollection.ok && renamedCollection.id == "folder:Temp Renamed");
    CHECK (root.getChildFile ("Temp Renamed").isDirectory());
    CHECK (! root.getChildFile ("Temp").exists());
    CHECK (library.renameCollection ("root", "Nope").error == PresetError::invalidName);

    // A real folder named Unfiled is disambiguated from root-level Unfiled.
    CHECK (library.createCollection ("Unfiled").ok);
    auto inUnfiledFolder = library.saveAs ("folder:Unfiled", "Folder Kit", kit, false);
    CHECK (inUnfiledFolder.ok);

    bool sawPseudo = false, sawReal = false;
    for (const auto& collection : library.listCollections())
        if (collection.id == "root")
        {
            sawPseudo = true;
            CHECK (collection.name == "Unfiled (root)");
        }
        else if (collection.id == "folder:Unfiled")
        {
            sawReal = true;
            CHECK (collection.name == "Unfiled");
        }
    CHECK (sawPseudo && sawReal);

    PresetInfo rootInfo, folderInfo;
    CHECK (infoForId (library, loose.id, rootInfo));
    CHECK (infoForId (library, inUnfiledFolder.id, folderInfo));
    CHECK (rootInfo.collection == "Unfiled (root)");
    CHECK (folderInfo.collection == "Unfiled");
    CHECK (rootInfo.id != folderInfo.id);

    // Legacy 0.3.12 save path still works and old files without METADATA load.
    CHECK (library.save ("User", "Legacy Kit", kit).wasOk());
    PresetInfo legacyInfo;
    bool foundLegacy = false;
    for (const auto& preset : library.scan())
        if (preset.collection == "User" && preset.name == "Legacy Kit")
        {
            legacyInfo = preset;
            foundLegacy = true;
        }
    CHECK (foundLegacy && legacyInfo.valid);
    CHECK (legacyInfo.tags.isEmpty() && ! legacyInfo.favorite);

    auto legacyMetadata = library.updateMetadata (legacyInfo.id, metadata);
    CHECK (legacyMetadata.ok);
    CHECK (infoForId (library, legacyInfo.id, legacyInfo));
    CHECK (legacyInfo.tags.size() == 2);

    juce::ValueTree legacyTree;
    CHECK (library.load (legacyInfo.file, legacyTree).wasOk());
    CHECK ((int) legacyTree.getProperty ("version") == PresetLibrary::formatVersion);
    CHECK (kitSignature (legacyTree) == signature);

    // Malformed metadata is tolerated on read and never breaks loading.
    const auto malformedFile = root.getChildFile ("User").getChildFile ("Malformed.shkpreset");
    malformedFile.replaceWithText (
        "<SHOOTERKIT_PRESET version=\"1\"><PARAMETERS/><PLAYLISTS version=\"3\"/>"
        "<METADATA version=\"1\"><TAG value=\"ok\"/>"
        "<TAG value=\"this-tag-is-far-too-long-for-the-metadata-limit\"/>"
        "</METADATA></SHOOTERKIT_PRESET>");
    PresetInfo malformedInfo;
    bool sawMalformed = false;
    for (const auto& preset : library.scan())
        if (preset.file == malformedFile)
        {
            malformedInfo = preset;
            sawMalformed = true;
        }
    CHECK (sawMalformed && malformedInfo.valid);
    CHECK (malformedInfo.tags.size() == 1 && malformedInfo.tags[0] == "ok");
    CHECK (library.load (malformedFile, legacyTree).wasOk());

    // Invalid XML is listed but rejected by load and duplicate.
    const auto brokenFile = root.getChildFile ("User").getChildFile ("Broken.shkpreset");
    brokenFile.replaceWithText ("this is not a preset");
    PresetInfo brokenInfo;
    bool sawBroken = false;
    for (const auto& preset : library.scan())
        if (preset.file == brokenFile)
        {
            brokenInfo = preset;
            sawBroken = true;
        }
    CHECK (sawBroken && ! brokenInfo.valid);
    CHECK (library.load (brokenFile, legacyTree).failed());
    CHECK (library.duplicate (brokenInfo.id).error == PresetError::invalidPreset);

    dir.deleteRecursively();
}

void testPresetBrowserIdentityAndSafety()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("ShooterVST-preset-safety-"
                                        + juce::String::toHexString (juce::Time::currentTimeMillis()));
    dir.createDirectory();

    const auto root = dir.getChildFile ("Library");
    PresetLibrary library (root);
    CHECK (library.createCollection ("A").ok);
    CHECK (library.createCollection ("B").ok);

    auto hit = makeWav (dir, "pb_identity.wav", 48000.0, 200, 0.2f, 2);
    CHECK (hit.existsAsFile());

    ShooterAudioProcessor processor;
    processor.getPresetLibrary().setRootDirectory (root);
    processor.getStore().addFiles (0, juce::StringArray { hit.getFullPathName() });
    processor.getStore().addFxSlot (0, EffectType::disperser);

    auto saved = processor.saveCurrentPresetAs ("folder:A", "Kit One", false);
    CHECK (saved.ok);
    CHECK (processor.getCurrentPresetId() == saved.id);
    CHECK (processor.getCurrentPresetName() == "Kit One");
    CHECK (processor.getCurrentPresetCollection() == "A");

    auto renamed = processor.renamePreset (saved.id, "Kit Renamed");
    CHECK (renamed.ok);
    CHECK (processor.getCurrentPresetId() == renamed.id);
    CHECK (processor.getCurrentPresetName() == "Kit Renamed");

    auto moved = processor.movePreset (renamed.id, "folder:B");
    CHECK (moved.ok);
    CHECK (processor.getCurrentPresetId() == moved.id);
    CHECK (processor.getCurrentPresetCollection() == "B");

    auto renamedCollection = processor.renamePresetCollection ("folder:B", "B Renamed");
    CHECK (renamedCollection.ok);
    CHECK (processor.getCurrentPresetCollection() == "B Renamed");
    CHECK (processor.getCurrentPresetId().startsWith ("folder:B Renamed/"));

    PresetInfo currentInfo;
    CHECK (processor.getPresetLibrary().find (processor.getCurrentPresetId(), currentInfo).ok);
    CHECK (currentInfo.name == "Kit Renamed");

    // Metadata edits never reload or reset the current kit.
    const auto playlistsBefore = processor.getStore().getNumPlaylists();
    const auto fxBefore = processor.getStore().getNumFxSlots (0);
    const auto* entryBefore = processor.getStore().getEntry (0, 0);
    CHECK (entryBefore != nullptr);
    const auto samplePathBefore = entryBefore != nullptr ? entryBefore->sample->path : juce::String();
    const auto rateBefore = processor.getValueTreeState()
                                .getRawParameterValue (ShooterAudioProcessor::rateId)->load();
    const auto identityBeforeMetadata = processor.getCurrentPresetId();

    PresetMetadata metadata;
    metadata.tags.add ("impact");
    metadata.favorite = true;
    CHECK (processor.updatePresetMetadata (processor.getCurrentPresetId(), metadata).ok);
    CHECK (processor.getStore().getNumPlaylists() == playlistsBefore);
    CHECK (processor.getStore().getNumFxSlots (0) == fxBefore);
    const auto* entryAfter = processor.getStore().getEntry (0, 0);
    CHECK (entryAfter != nullptr);
    CHECK ((entryAfter != nullptr ? entryAfter->sample->path : juce::String()) == samplePathBefore);
    CHECK (processor.getCurrentPresetId() == identityBeforeMetadata);
    CHECK (processor.getCurrentPresetName() == "Kit Renamed");
    CHECK (std::abs (processor.getValueTreeState()
                         .getRawParameterValue (ShooterAudioProcessor::rateId)->load()
                     - rateBefore) < 0.001f);

    // Host-state roundtrip preserves the explicit identity, including after a
    // collection rename, and does not leak it into a saved preset tree.
    juce::MemoryBlock state;
    processor.getStateInformation (state);

    ShooterAudioProcessor restored;
    restored.getPresetLibrary().setRootDirectory (root);
    restored.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (restored.getCurrentPresetId() == processor.getCurrentPresetId());
    CHECK (restored.getCurrentPresetName() == "Kit Renamed");
    CHECK (restored.getCurrentPresetCollection() == "B Renamed");

    auto restoredPreset = restored.createPresetState();
    CHECK (! restoredPreset.getChildWithName ("PARAMETERS")
                 .hasProperty (ShooterAudioProcessor::statePresetId));
    CHECK (! restoredPreset.hasProperty (ShooterAudioProcessor::statePresetId));

    // Duplicate names across collections remain distinct.
    auto sameInA = processor.saveCurrentPresetAs ("folder:A", "Shared Name", false);
    CHECK (sameInA.ok);
    auto sameInB = processor.saveCurrentPresetAs ("folder:B Renamed", "Shared Name", false);
    CHECK (sameInB.ok);
    CHECK (sameInA.id != sameInB.id);

    auto loadA = processor.getPresetLibrary().find (sameInA.id, currentInfo);
    CHECK (loadA.ok && currentInfo.collection == "A");
    auto loadB = processor.getPresetLibrary().find (sameInB.id, currentInfo);
    CHECK (loadB.ok && currentInfo.collection == "B Renamed");

    // Traversal, wrong extensions and missing files are rejected.
    PresetInfo rejected;
    CHECK (! processor.getPresetLibrary().find ("root:../evil.shkpreset", rejected).ok);
    CHECK (! processor.getPresetLibrary().find ("folder:../evil/x.shkpreset", rejected).ok);
    CHECK (! processor.getPresetLibrary().find ("folder:A/../../evil.shkpreset", rejected).ok);
    CHECK (! processor.getPresetLibrary().find ("folder:A/missing.shkpreset", rejected).ok);
    CHECK (! processor.getPresetLibrary().find ("/tmp/evil.shkpreset", rejected).ok);
    CHECK (processor.saveCurrentPresetAs ("folder:../Escape", "Evil", false).error
           == PresetError::invalidId);
    CHECK (! dir.getChildFile ("Escape").exists());

    // Symlinked folders/files cannot expose or write outside the library.
    const auto outside = dir.getChildFile ("Outside");
    outside.createDirectory();
    PresetLibrary outsideLibrary (outside);
    auto outsidePreset = outsideLibrary.saveAs ("root", "Outside Evil", processor.createPresetState(), false);
    CHECK (outsidePreset.ok);

    const auto linkedFolder = root.getChildFile ("Linked");
    const auto folderLinkMade = outside.createSymbolicLink (linkedFolder, false);

    if (folderLinkMade && linkedFolder.isSymbolicLink())
    {
        CHECK (! processor.getPresetLibrary().find ("folder:Linked/Outside Evil.shkpreset", rejected).ok);
        bool listed = false;
        for (const auto& collection : processor.getPresetLibrary().listCollections())
            if (collection.name == "Linked")
                listed = true;
        CHECK (! listed);
        for (const auto& preset : processor.getPresetLibrary().scan())
            CHECK (preset.collection != "Linked");
    }

    const auto linkedPreset = root.getChildFile ("Linked Evil.shkpreset");
    const auto fileLinkMade = outside.getChildFile ("Outside Evil.shkpreset")
                                  .createSymbolicLink (linkedPreset, false);

    if (fileLinkMade && linkedPreset.isSymbolicLink())
    {
        CHECK (! processor.getPresetLibrary().find ("root:Linked Evil.shkpreset", rejected).ok);
        for (const auto& preset : processor.getPresetLibrary().scan())
            CHECK (preset.id != "root:Linked Evil.shkpreset");
    }

    // Old state without identity properties still loads and reports no preset.
    ShooterAudioProcessor legacyState;
    juce::ValueTree oldTree ("shooterKit");
    oldTree.setProperty ("schema", 1, nullptr);
    juce::MemoryBlock oldBlock;
    if (auto xml = oldTree.createXml())
        juce::AudioProcessor::copyXmlToBinary (*xml, oldBlock);
    legacyState.setStateInformation (oldBlock.getData(), (int) oldBlock.getSize());
    CHECK (legacyState.getCurrentPresetId().isEmpty());
    CHECK (legacyState.getCurrentPresetName() == "No preset");

    dir.deleteRecursively();
}

void testCombinedPresetModelRoundtrip()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("ShooterVST-model-presets-"
                                        + juce::String::toHexString (juce::Time::currentTimeMillis()));
    dir.createDirectory();

    const auto root = dir.getChildFile ("Library");
    const auto sampleDir = dir.getChildFile ("Samples");
    sampleDir.createDirectory();
    const auto hit = makeWav (sampleDir, "model_hit.wav", 48000.0, 240, 0.3f, 2);
    CHECK (hit.existsAsFile());

    ShooterAudioProcessor processor;
    processor.getPresetLibrary().setRootDirectory (root);
    CHECK (processor.createPresetCollection ("Models").ok);
    auto& store = processor.getStore();
    store.addFiles (0, juce::StringArray { hit.getFullPathName() });
    CHECK (store.addFxSlot (0, EffectType::disperser));

    const auto* added = store.getFxSlot (0, 0);
    CHECK (added != nullptr);

    if (added == nullptr)
    {
        dir.deleteRecursively();
        return;
    }

    const auto slotId = added->id;
    CHECK (added->modelVersion == 1);
    CHECK (store.setFxParam (0, slotId, 0, 24.0f));
    CHECK (store.setFxParam (0, slotId, 1, 7000.0f));
    CHECK (store.setFxParam (0, slotId, 2, 80.0f));
    CHECK (store.setFxParam (0, slotId, 3, 12.0f));

    const auto samplePath = store.getEntry (0, 0)->sample->path;
    CHECK (processor.savePreset ("Models", "Measured Kit").wasOk());

    auto currentId = processor.getCurrentPresetId();
    auto currentName = processor.getCurrentPresetName();
    CHECK (currentId.isNotEmpty());
    CHECK (currentName == "Measured Kit");

    // Metadata edits must not reload the kit, move the current identity or
    // change the sample reference.
    shooter::PresetMetadata metadata;
    metadata.favorite = true;
    metadata.author = "Test";
    metadata.description = "Measured model preset";
    metadata.tags.add ("measured");
    CHECK (processor.updatePresetMetadata (currentId, metadata).ok);
    CHECK (processor.getCurrentPresetId() == currentId);
    CHECK (processor.getCurrentPresetName() == currentName);
    CHECK (store.getNumFxSlots (0) == 1);
    CHECK (store.getEntry (0, 0)->sample->path == samplePath);

    CHECK (processor.createPresetCollection ("Moved").ok);
    const auto renamedCurrent = processor.renamePreset (currentId, "Measured Kit Renamed");
    CHECK (renamedCurrent.ok);
    CHECK (processor.getCurrentPresetId() == renamedCurrent.id);
    CHECK (processor.getCurrentPresetName() == "Measured Kit Renamed");
    const auto movedCurrent = processor.movePreset (renamedCurrent.id, "folder:Moved");
    CHECK (movedCurrent.ok);
    CHECK (processor.getCurrentPresetId() == movedCurrent.id);
    CHECK (processor.getCurrentPresetCollection() == "Moved");

    currentId = movedCurrent.id;
    currentName = "Measured Kit Renamed";

    const auto* afterMetadata = store.getFxSlot (0, 0);
    CHECK (afterMetadata != nullptr);

    if (afterMetadata != nullptr)
    {
        CHECK (afterMetadata->modelVersion == 1);
        CHECK_NEAR (afterMetadata->param (0), 24.0f);
        CHECK_NEAR (afterMetadata->param (1), 7000.0f);
        CHECK_NEAR (afterMetadata->param (2), 80.0f);
        CHECK_NEAR (afterMetadata->param (3), 12.0f);
    }

    // Duplicate, move and rename keep the measured model and all four values.
    const auto copy = processor.duplicatePreset (currentId, "folder:Models");
    CHECK (copy.ok);
    CHECK (processor.getCurrentPresetId() == currentId);
    const auto moved = processor.movePreset (copy.id, "folder:Moved");
    CHECK (moved.ok);
    const auto renamed = processor.renamePreset (moved.id, "Measured Renamed");
    CHECK (renamed.ok);

    PresetInfo finalInfo;
    CHECK (processor.getPresetLibrary().find (renamed.id, finalInfo).ok);
    juce::ValueTree loaded;
    CHECK (processor.getPresetLibrary().load (finalInfo.file, loaded).wasOk());

    const auto loadedPlaylists = loaded.getChildWithName ("PLAYLISTS");

    if (loadedPlaylists.isValid())
    {
        const auto loadedLane = loadedPlaylists.getChild (0);
        const auto loadedFx = loadedLane.getChildWithName ("FXSLOT");
        CHECK (loadedFx.isValid());
        CHECK ((int) loadedFx.getProperty ("model", 0) == 1);
        CHECK_NEAR ((float) (double) loadedFx.getProperty ("p0", 0.0), 24.0f);
        CHECK_NEAR ((float) (double) loadedFx.getProperty ("p1", 0.0), 7000.0f);
        CHECK_NEAR ((float) (double) loadedFx.getProperty ("p2", 0.0), 80.0f);
        CHECK_NEAR ((float) (double) loadedFx.getProperty ("p3", 0.0), 12.0f);
    }

    Engine engine;
    PlaylistStore restored (engine);
    CHECK (restored.restoreState (loadedPlaylists));
    const auto* restoredSlot = restored.getFxSlot (0, 0);
    CHECK (restoredSlot != nullptr);

    if (restoredSlot != nullptr)
    {
        CHECK (restoredSlot->modelVersion == 1);
        CHECK_NEAR (restoredSlot->param (0), 24.0f);
        CHECK_NEAR (restoredSlot->param (1), 7000.0f);
        CHECK_NEAR (restoredSlot->param (2), 80.0f);
        CHECK_NEAR (restoredSlot->param (3), 12.0f);
    }

    // A legacy three-parameter Disperser stays model 0; its absent model and
    // missing p3 must not be silently converted to measured defaults.
    auto legacyState = store.createState();
    auto legacyLane = legacyState.getChild (0);

    if (legacyLane.isValid())
    {
        auto legacyFx = legacyLane.getChildWithName ("FXSLOT");

        if (legacyFx.isValid())
        {
            legacyFx.setProperty ("model", 0, nullptr);
            legacyFx.setProperty ("p0", 50.0, nullptr);
            legacyFx.setProperty ("p1", 1200.0, nullptr);
            legacyFx.setProperty ("p2", 90.0, nullptr);
            legacyFx.removeProperty ("p3", nullptr);
        }
    }

    juce::ValueTree legacyPreset ("SHOOTERKIT_PRESET");
    legacyPreset.setProperty ("version", 1, nullptr);
    legacyPreset.addChild (legacyState.createCopy(), -1, nullptr);

    PresetLibrary library (root);
    CHECK (library.saveAs ("folder:Models", "Legacy Kit", legacyPreset, false).ok);
    const auto legacyPresets = library.scan();
    const PresetInfo* legacyInfo = nullptr;

    for (const auto& preset : legacyPresets)
        if (preset.name == "Legacy Kit")
            legacyInfo = &preset;

    CHECK (legacyInfo != nullptr);

    if (legacyInfo != nullptr)
    {
        juce::ValueTree legacyLoaded;
        CHECK (library.load (legacyInfo->file, legacyLoaded).wasOk());
        Engine legacyEngine;
        PlaylistStore legacyStore (legacyEngine);
        CHECK (legacyStore.restoreState (legacyLoaded.getChildWithName ("PLAYLISTS")));
        const auto* legacySlot = legacyStore.getFxSlot (0, 0);
        CHECK (legacySlot != nullptr);

        if (legacySlot != nullptr)
        {
            CHECK (legacySlot->modelVersion == 0);
            CHECK_NEAR (legacySlot->param (0), 50.0f);
            CHECK_NEAR (legacySlot->param (1), 1200.0f);
            CHECK_NEAR (legacySlot->param (2), 90.0f);
        }
    }

    // Model-aware preset validation rejects an impossible model and a
    // non-finite measured parameter before any file is replaced.
    auto badModel = loaded.createCopy();
    auto badFx = badModel.getChildWithName ("PLAYLISTS").getChild (0).getChildWithName ("FXSLOT");
    badFx.setProperty ("model", 2, nullptr);

    if (badFx.getParent().isValid())
        CHECK (library.saveAs ("folder:Models", "Bad Model", badModel, false).error
               == PresetError::invalidPreset);

    auto badValue = loaded.createCopy();
    auto badValueFx = badValue.getChildWithName ("PLAYLISTS").getChild (0).getChildWithName ("FXSLOT");
    badValueFx.setProperty ("p3", std::numeric_limits<double>::quiet_NaN(), nullptr);
    CHECK (library.saveAs ("folder:Models", "Bad Value", badValue, false).error
           == PresetError::invalidPreset);

    // Out-of-range finite values are accepted for compatibility and clamped by
    // the actual model-aware store descriptor on restore.
    auto clampedState = loaded.createCopy();
    auto clampedFx = clampedState.getChildWithName ("PLAYLISTS").getChild (0)
                          .getChildWithName ("FXSLOT");
    clampedFx.setProperty ("p0", 999.0, nullptr);
    clampedFx.setProperty ("p1", 99999.0, nullptr);
    clampedFx.setProperty ("p2", -5.0, nullptr);
    clampedFx.setProperty ("p3", 99.0, nullptr);
    const auto clampedSave = library.saveAs ("folder:Models", "Clamped Kit", clampedState, false);
    CHECK (clampedSave.ok);
    PresetInfo clampedInfo;
    CHECK (library.find (clampedSave.id, clampedInfo).ok);
    juce::ValueTree clampedLoaded;
    CHECK (library.load (clampedInfo.file, clampedLoaded).wasOk());
    Engine clampedEngine;
    PlaylistStore clampedStore (clampedEngine);
    CHECK (clampedStore.restoreState (clampedLoaded.getChildWithName ("PLAYLISTS")));
    const auto* clampedSlot = clampedStore.getFxSlot (0, 0);
    CHECK (clampedSlot != nullptr);

    if (clampedSlot != nullptr)
    {
        CHECK_NEAR (clampedSlot->param (0), 32.0f);
        CHECK_NEAR (clampedSlot->param (1), 20000.0f);
        CHECK_NEAR (clampedSlot->param (2), 0.0f);
        CHECK_NEAR (clampedSlot->param (3), 16.0f);
    }

    dir.deleteRecursively();
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("ShooterVST-tests-" + juce::String::toHexString (juce::Time::currentTimeMillis()));
    dir.createDirectory();

    if (! dir.isDirectory())
    {
        std::cout << "Cannot create fixture directory" << std::endl;
        return 2;
    }

    std::cout << "Fixtures: " << dir.getFullPathName() << std::endl;

    testEngineStackFootprint();
    testHeldPreview (dir);
    testSimultaneousTrigger (dir);
    testIndependentRoundRobin (dir);
    testRepeatTiming (dir);
    testRepeatIntervalAcrossHundredMs (dir);
    testPlaylistModes (dir);
    testPlaylistModePersistence (dir);
    testReleaseStopsNewHits (dir);
    testOneShotMode (dir);
    testEmptyPlaylistsIgnored (dir);
    testTailFinishesAfterRelease (dir);
    testBlockOffset (dir);
    testSourceSampleRateDuration (dir);
    testStereoPreservedAndSwap (dir);
    testLegacyMono (dir);
    testInvertPanLevel (dir);
    testTunePitch (dir);
    testReverse (dir);
    testTrim (dir);
    testEditAppliesOnNextTrigger (dir);
    testSixPlaylistRoundRobin (dir);
    testStoreEditLeavesRunningVoiceUntouched (dir);
    testEffectNeutralAndSafety();
    testLaneRoutingAndChain (dir);
    testLaneRemovalStopsOnlyThatLane (dir);
    testLaneMixSmoothsRunningTail (dir);
    testEffectBlockPartitionAndSampleRates (dir);
    testRackModelAndState();
    testPresetLibraryRoundtrip();
    testV2MigrationKeepsAudioAndNeutralMix (dir);
    testPresetLoadReplacesAndRecallsAudio (dir);
    testSelectionModel();
    testCustomPlaylistLimitsAndRename();
    testStoreEditsSharedFileIndependent (dir);
    testPlaylistPersistence (dir);
    testPlaylistRenamePreservesRoutingAndRoundtrip (dir);
    testV1FixtureMigration (dir);
    testV1SwapPromotesToStereo (dir);
    testTransientDetectorKnownOnsets();
    testTransientDetectorGates();
    testTransientSensitivityMapping();
    testTransientSensitivitySelection();
    testTransientDetectorMinimumSpacing();
    testTransientDetectorSampleRates();
    testTransientDetectorStereo();
    testTransientDetectorBoundedWork();
    testNextTransientStorePersistenceAndAudition (dir);
    testNextTransientSensitivityAndCache (dir);
    testTransientCacheIsBounded (dir);
    testEditorLayoutGeometry();
    testEditorEmptyChainHasNoDecorativeCards();
    testEditorChainGestures();
    testEditorFxChainFollowsPlaylistClicks (dir);
    testEditorDeleteSelectedSampleShortcut (dir);
    testEditorActiveLaneSurvivesDeletion();
    testEditorPresetLoadNeverSilentlyRetargets (dir);
    testEditorNextTransientButton (dir);
    testLegacyInvertStateWithoutPolarityUi (dir);
    testEditorSelectionCuesAtTwoWidths (dir);
    testEditorDesignLayoutAtTwoWidths (dir);
    testPresetBrowserLibraryOperations();
    testPresetBrowserIdentityAndSafety();
    testCombinedPresetModelRoundtrip();

    failures += shooter_audit::runOffsetTests (&check);
    failures += shooter_audit::runEffectRegressionTests (&check);
    failures += shooter_audit::runMeasuredDisperserTests (&check);

    std::cout << checks << " checks, " << failures << " failures" << std::endl;

    if (failures == 0)
        std::cout << "ALL TESTS PASSED" << std::endl;

    dir.deleteRecursively();
    return failures == 0 ? 0 : 1;
}
