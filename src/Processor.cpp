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

    // Identity lives at the host-state root, not inside a saved preset.
    tree.removeProperty (statePresetId, nullptr);
    tree.removeProperty (statePresetName, nullptr);
    tree.removeProperty (statePresetCollection, nullptr);
    tree.setProperty (statePresetId, currentPresetId, nullptr);
    tree.setProperty (statePresetName, currentPresetName, nullptr);
    tree.setProperty (statePresetCollection, currentPresetCollection, nullptr);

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

    // Read and strip identity before replacing the APVTS state so a preset
    // snapshot can never carry the previous session's identity.
    currentPresetId = tree.getProperty (statePresetId, "").toString().substring (0, 1024);
    currentPresetName = tree.getProperty (statePresetName, "No preset").toString()
                            .substring (0, 128);
    currentPresetCollection = tree.getProperty (statePresetCollection, "").toString()
                                  .substring (0, 128);

    if (currentPresetName.isEmpty())
        currentPresetName = "No preset";

    tree.removeProperty (statePresetId, nullptr);
    tree.removeProperty (statePresetName, nullptr);
    tree.removeProperty (statePresetCollection, nullptr);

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

        if (name.toString() == statePresetId || name.toString() == statePresetName || name.toString() == statePresetCollection)
            continue;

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
    {
        currentPresetId = presetLibrary.idForFile (savedFile);
        currentPresetName = savedFile.getFileNameWithoutExtension();

        PresetInfo info;

        if (currentPresetId.isNotEmpty() && presetLibrary.find (currentPresetId, info).ok)
            currentPresetCollection = info.collection;
        else
            currentPresetCollection = collection;
    }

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

    currentPresetId = presetLibrary.idForFile (file);
    currentPresetName = file.getFileNameWithoutExtension();
    currentPresetCollection.clear();

    if (currentPresetId.isNotEmpty())
    {
        PresetInfo info;

        if (presetLibrary.find (currentPresetId, info).ok)
            currentPresetCollection = info.collection;
    }

    return juce::Result::ok();
}

void ShooterAudioProcessor::adoptPresetIdentity (const PresetResult& result)
{
    if (! result.ok)
        return;

    currentPresetId = result.id;
    currentPresetName = result.name;
    currentPresetCollection = result.collection;
}

PresetResult ShooterAudioProcessor::saveCurrentPresetAs (const juce::String& collectionId,
                                                         const juce::String& name,
                                                         bool overwrite)
{
    PresetInfo info;
    const auto result = presetLibrary.saveAs (collectionId, name, createPresetState(),
                                              overwrite, &info);

    if (result.ok)
        adoptPresetIdentity (result);

    return result;
}

PresetResult ShooterAudioProcessor::duplicatePreset (const juce::String& id,
                                                     const juce::String& targetCollectionId)
{
    PresetInfo info;
    return presetLibrary.duplicate (id, targetCollectionId, &info);
}

PresetResult ShooterAudioProcessor::renamePreset (const juce::String& id,
                                                  const juce::String& newName)
{
    const auto wasCurrent = id == currentPresetId;
    PresetInfo info;
    const auto result = presetLibrary.rename (id, newName, &info);

    if (result.ok && wasCurrent)
        adoptPresetIdentity (result);

    return result;
}

PresetResult ShooterAudioProcessor::movePreset (const juce::String& id,
                                                const juce::String& targetCollectionId)
{
    const auto wasCurrent = id == currentPresetId;
    PresetInfo info;
    const auto result = presetLibrary.move (id, targetCollectionId, &info);

    if (result.ok && wasCurrent)
        adoptPresetIdentity (result);

    return result;
}

PresetResult ShooterAudioProcessor::updatePresetMetadata (const juce::String& id,
                                                          const PresetMetadata& metadata)
{
    PresetInfo info;
    return presetLibrary.updateMetadata (id, metadata, &info);
}

PresetResult ShooterAudioProcessor::createPresetCollection (const juce::String& name)
{
    PresetCollection info;
    return presetLibrary.createCollection (name, &info);
}

PresetResult ShooterAudioProcessor::renamePresetCollection (const juce::String& collectionId,
                                                            const juce::String& newName)
{
    const auto oldPrefix = collectionId + "/";
    const auto oldCollectionName = collectionId.startsWith ("folder:")
        ? collectionId.substring (7) : collectionId;
    const auto wasCurrent = currentPresetId.startsWith (oldPrefix);

    PresetCollection info;
    const auto result = presetLibrary.renameCollection (collectionId, newName, &info);

    if (result.ok)
    {
        if (wasCurrent)
        {
            currentPresetId = result.collectionId + "/"
                + currentPresetId.fromFirstOccurrenceOf ("/", false, false);
            currentPresetCollection = result.name;
        }
        else if (currentPresetCollection == oldCollectionName)
        {
            currentPresetCollection = result.name;
        }
    }

    return result;
}

} // namespace shooter
