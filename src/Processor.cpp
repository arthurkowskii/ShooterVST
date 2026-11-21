#include "Processor.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>

#include "PluginEditor.h"

namespace shooter
{

juce::AudioProcessorValueTreeState::ParameterLayout ShooterAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { holdRepeatId, 1 }, "Hold Repeat", true));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { rateId, 1 }, "Repeat Rate",
        juce::NormalisableRange<float> (0.5f, 30.0f, 0.01f, 0.35f), 8.0f,
        juce::AudioParameterFloatAttributes().withLabel ("Hz")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { gainId, 1 }, "Gain",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    return { params.begin(), params.end() };
}

ShooterAudioProcessor::ShooterAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      store (engine),
      apvts (*this, nullptr, "shooterKit", createParameterLayout())
{
    apvts.state.setProperty ("schema", 1, nullptr);
}

void ShooterAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
}

void ShooterAudioProcessor::releaseResources()
{
    engine.reset();
}

void ShooterAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    engine.setRepeatEnabled (*apvts.getRawParameterValue (holdRepeatId) > 0.5f);
    engine.setRateHz (*apvts.getRawParameterValue (rateId));
    engine.setGainDb (*apvts.getRawParameterValue (gainId));

    engine.process (buffer, midi);
    midi.clear();
}

juce::AudioProcessorEditor* ShooterAudioProcessor::createEditor()
{
    return new ShooterAudioProcessorEditor (*this);
}

void ShooterAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto tree = apvts.copyState();

    for (int i = tree.getNumChildren(); --i >= 0;)
        if (tree.getChild (i).hasType (playlistsNode))
            tree.removeChild (i, nullptr);

    tree.addChild (store.createState(), -1, nullptr);

    if (auto xml = tree.createXml())
        copyXmlToBinary (*xml, destData);
}

void ShooterAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);

    if (xml == nullptr)
        return;

    auto tree = juce::ValueTree::fromXml (*xml);

    if (! tree.isValid())
        return;

    store.restoreState (tree.getChildWithName (playlistsNode));
    apvts.replaceState (tree);
}

juce::ValueTree ShooterAudioProcessor::createPresetState()
{
    juce::ValueTree root ("SHOOTERKIT_PRESET");
    root.setProperty ("version", PresetLibrary::formatVersion, nullptr);

    // The host state root is "shooterKit"; wrap its properties and PARAM
    // children in a dedicated node so a preset can carry them unambiguously.
    const auto source = apvts.copyState();
    juce::ValueTree parameters ("PARAMETERS");

    for (int i = 0; i < source.getNumProperties(); ++i)
    {
        const auto name = source.getPropertyName (i);
        parameters.setProperty (name, source.getProperty (name), nullptr);
    }

    for (const auto& child : source)
        parameters.addChild (child.createCopy(), -1, nullptr);

    root.addChild (parameters, -1, nullptr);
    root.addChild (store.createState(), -1, nullptr);

    return root;
}

juce::Result ShooterAudioProcessor::savePreset (const juce::String& collection,
                                                const juce::String& name, bool overwrite)
{
    juce::File savedFile;
    const auto result = presetLibrary.save (collection, name, createPresetState(), overwrite, &savedFile);

    if (result.wasOk())
        currentPresetName = savedFile.getFileNameWithoutExtension();

    return result;
}

juce::Result ShooterAudioProcessor::loadPreset (const juce::File& file)
{
    juce::ValueTree preset;

    // Validation happens before anything is applied: a malformed or missing
    // preset leaves the current kit exactly as it was.
    const auto loaded = presetLibrary.load (file, preset);

    if (loaded.failed())
        return loaded;

    const auto playlists = preset.getChildWithName (playlistsNode);

    if (! store.restoreState (playlists))
        return juce::Result::fail ("Preset playlist data was rejected");

    const auto parameters = preset.getChildWithName ("PARAMETERS");

    if (parameters.isValid())
    {
        juce::ValueTree state ("shooterKit");

        for (int i = 0; i < parameters.getNumProperties(); ++i)
        {
            const auto name = parameters.getPropertyName (i);
            state.setProperty (name, parameters.getProperty (name), nullptr);
        }

        for (const auto& child : parameters)
            state.addChild (child.createCopy(), -1, nullptr);

        apvts.replaceState (state);
    }

    currentPresetName = file.getFileNameWithoutExtension();
    return juce::Result::ok();
}

} // namespace shooter
