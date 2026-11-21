#pragma once

#include "Engine.h"
#include "PlaylistStore.h"
#include "PresetLibrary.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace shooter
{

class ShooterAudioProcessor : public juce::AudioProcessor
{
public:
    ShooterAudioProcessor();
    ~ShooterAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Shooter Kit"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    Engine& getEngine() noexcept { return engine; }
    PlaylistStore& getStore() noexcept { return store; }
    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts; }
    PresetLibrary& getPresetLibrary() noexcept { return presetLibrary; }

    /** Full kit as a complete, versioned preset tree (global parameters,
        playlists, samples by reference, edits, lane mix and insert racks). */
    juce::ValueTree createPresetState();

    juce::Result savePreset (const juce::String& collection, const juce::String& name,
                             bool overwrite = false);
    juce::Result loadPreset (const juce::File& file);

    juce::String getCurrentPresetName() const { return currentPresetName; }
    void setCurrentPresetName (const juce::String& name) { currentPresetName = name; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    static constexpr const char* holdRepeatId = "holdRepeat";
    static constexpr const char* rateId = "repeatRate";
    static constexpr const char* gainId = "gainDb";
    static constexpr const char* playlistsNode = "PLAYLISTS";

private:
    Engine engine;
    PlaylistStore store;
    juce::AudioProcessorValueTreeState apvts;
    PresetLibrary presetLibrary;
    juce::String currentPresetName { "No preset" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShooterAudioProcessor)
};

} // namespace shooter
