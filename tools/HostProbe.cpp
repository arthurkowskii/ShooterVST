#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <iostream>

namespace
{
bool bufferIsFinite (const juce::AudioBuffer<float>& buffer)
{
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            if (! std::isfinite (buffer.getSample (ch, i)))
                return false;

    return true;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cout << "Usage: shooter_host_probe <path-to-vst3>" << std::endl;
        return 2;
    }

    constexpr double probeSampleRate = 48000.0;
    constexpr int probeBlockSize = 512;

    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::AudioPluginFormatManager formats;
    juce::addDefaultFormatsToManager (formats);

    const juce::String path (argv[1]);
    juce::OwnedArray<juce::PluginDescription> descriptions;

    for (int i = 0; i < formats.getNumFormats(); ++i)
        formats.getFormat (i)->findAllTypesForFile (descriptions, path);

    std::cout << "PROBE descriptions=" << descriptions.size() << std::endl;

    if (descriptions.isEmpty())
    {
        std::cout << "PROBE FAIL no plugin description found" << std::endl;
        return 1;
    }

    juce::String error;
    auto instance = formats.createPluginInstance (*descriptions[0], probeSampleRate, probeBlockSize, error);

    if (instance == nullptr)
    {
        std::cout << "PROBE FAIL instantiate: " << error << std::endl;
        return 1;
    }

    const auto& description = *descriptions[0];
    std::cout << "PROBE name=" << instance->getName()
              << " acceptsMidi=" << (instance->acceptsMidi() ? "yes" : "no")
              << " hasEditor=" << (instance->hasEditor() ? "yes" : "no")
              << " version=" << description.version
              << " manufacturer=" << description.manufacturerName
              << " uniqueId=" << juce::String::toHexString ((juce::int64) description.uniqueId)
              << std::endl;
    std::cout << "PROBE identifier=" << description.createIdentifierString() << std::endl;

    if (! instance->acceptsMidi())
    {
        std::cout << "PROBE FAIL plugin does not accept MIDI" << std::endl;
        return 1;
    }

    instance->enableAllBuses();
    instance->prepareToPlay (probeSampleRate, probeBlockSize);

    juce::AudioBuffer<float> buffer (2, probeBlockSize);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    buffer.clear();
    instance->processBlock (buffer, midi);

    if (! bufferIsFinite (buffer))
    {
        std::cout << "PROBE FAIL non-finite output" << std::endl;
        return 1;
    }

    for (int block = 0; block < 8; ++block)
    {
        juce::MidiBuffer empty;
        buffer.clear();
        instance->processBlock (buffer, empty);

        if (! bufferIsFinite (buffer))
        {
            std::cout << "PROBE FAIL non-finite output on block " << block << std::endl;
            return 1;
        }
    }

    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
    buffer.clear();
    instance->processBlock (buffer, midi);

    juce::MemoryBlock state;
    instance->getStateInformation (state);
    std::cout << "PROBE stateBytes=" << state.getSize() << std::endl;

    if (state.getSize() == 0)
    {
        std::cout << "PROBE FAIL empty state" << std::endl;
        return 1;
    }

    instance->setStateInformation (state.getData(), (int) state.getSize());
    instance->releaseResources();

    std::cout << "PROBE OK plugin loaded, MIDI processed, state round-tripped" << std::endl;
    return 0;
}
