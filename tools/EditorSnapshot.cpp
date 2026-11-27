#include "Processor.h"
#include "PluginEditor.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <iostream>

namespace
{
juce::File makeWav (const juce::File& dir, const juce::String& name, float amplitude,
                    int frames, int channels = 2)
{
    juce::WavAudioFormat wav;
    auto file = dir.getChildFile (name);
    file.deleteFile();

    std::unique_ptr<juce::FileOutputStream> stream (file.createOutputStream());

    if (stream == nullptr)
        return {};

    std::unique_ptr<juce::AudioFormatWriter> writer (
        wav.createWriterFor (stream.get(), 48000.0, (unsigned int) channels, 24, {}, 0));

    if (writer == nullptr)
        return {};

    stream.release();

    juce::AudioBuffer<float> buffer (channels, frames);
    buffer.clear();

    // Decaying metallic burst with a detuned second channel so the stereo
    // waveform and L/R swap are visibly real.
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < frames; ++i)
        {
            const auto t = (float) i / (float) frames;
            const auto frequency = ch == 0 ? 90.0f : 66.0f;
            buffer.setSample (ch, i, amplitude * std::exp (-5.0f * t) * std::sin (t * frequency));
        }

    writer->writeFromAudioSampleBuffer (buffer, 0, frames);
    writer->flush();
    return file;
}

/** The editor's own public actions, then what the strip actually laid out: the
    compact header, card count, signal order and whether + is on screen. */
void printStripState (shooter::ShooterAudioProcessorEditor& editor, const char* mode)
{
    auto& chain = editor.getFxChain();
    auto& store = editor.getStore();
    const auto active = editor.getActivePlaylist();

    int lastRight = -1;
    bool ordered = true;

    for (int i = 0; i < chain.getNumCards(); ++i)
    {
        auto* card = chain.getCard (i);

        if (card == nullptr)
            continue;

        ordered = ordered && card->getX() >= lastRight;
        lastRight = card->getRight();
    }

    const auto addVisible = chain.getAddCard().getRight() <= chain.getVisibleCardsWidth();
    const auto addAtEnd = chain.getNumCards() == 0
                              || chain.getAddCard().getX() > lastRight;

    std::cout << "STRIP mode=" << mode
              << " active=" << active
              << " lane=" << store.getPlaylistName (active)
              << " cards=" << chain.getNumCards()
              << " slots=" << store.getNumFxSlots (active)
              << " ordered=" << (ordered ? 1 : 0)
              << " addAtEnd=" << (addAtEnd ? 1 : 0)
              << " addVisible=" << (addVisible ? 1 : 0)
              << std::endl;

    std::cout << "CHAIN_HEADER \"" << chain.getHeaderTitleText() << "\"" << std::endl;
}

/** Clicks the lane header through the component handler a real click reaches. */
void clickLaneHeader (shooter::ShooterAudioProcessorEditor& editor, int playlist)
{
    auto* lane = editor.getLaneForPlaylist (playlist);

    if (lane == nullptr)
    {
        std::cout << "SNAPSHOT FAIL no lane " << playlist << std::endl;
        return;
    }

    const auto now = juce::Time::getCurrentTime();
    const juce::Point<int> position (60, 12);
    juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(),
                            position.toFloat(), juce::ModifierKeys(),
                            1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            lane, lane, now, position.toFloat(), now, 1, false);
    lane->mouseDown (event);
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cout << "Usage: shooter_editor_snapshot <out.png> [single|multi|empty|min|multi-min]" << std::endl;
        return 2;
    }

    const juce::String mode = argc > 2 ? juce::String (argv[2]) : juce::String ("single");

    if (mode != "single" && mode != "multi" && mode != "empty" && mode != "min"
        && mode != "multi-min")
    {
        std::cout << "Unknown mode: " << mode << std::endl;
        return 2;
    }

    juce::ScopedJuceInitialiser_GUI juceInit;

    const juce::File output (argv[1]);
    const auto fixtureDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getChildFile ("ShooterVST-snapshot-" + juce::String::toHexString (juce::Time::currentTimeMillis()));
    fixtureDir.createDirectory();

    shooter::ShooterAudioProcessor processor;
    auto& store = processor.getStore();

    const float levels[] = { 0.35f, 0.55f, 0.30f, 0.22f };
    const char* names[] = { "transient_hit.wav", "kick_body.wav", "mech_servo.wav", "tail_room.wav" };

    for (int p = 0; p < shooter::numDefaultPlaylists; ++p)
    {
        auto file = makeWav (fixtureDir, juce::String (p) + "_" + names[p], levels[p], 8000 + p * 4000);

        if (file.existsAsFile())
            store.addFiles (p, juce::StringArray { file.getFullPathName() });
    }

    // Extra transient layers so the multi-selection screenshot has a range.
    for (int i = 1; i <= 2; ++i)
    {
        auto file = makeWav (fixtureDir, "transient_layer_" + juce::String (i) + ".wav",
                             0.20f + 0.05f * (float) i, 6000 + i * 1500);

        if (file.existsAsFile())
            store.addFiles (0, juce::StringArray { file.getFullPathName() });
    }

    // One deliberately missing entry to show the [missing] marker in the UI.
    store.addFiles (3, juce::StringArray { fixtureDir.getChildFile ("missing_tail.wav").getFullPathName() });

    // Two custom lanes prove naming and the horizontal strip.
    const auto muzzle = store.addCustomPlaylist ("Muzzle");
    const auto shell = store.addCustomPlaylist ("Shell");

    if (muzzle >= 0)
    {
        auto file = makeWav (fixtureDir, "muzzle_burst.wav", 0.42f, 9000);
        store.addFiles (muzzle, juce::StringArray { file.getFullPathName() });
        store.applyEdit ({ { muzzle, 0 } }, shooter::EditField::Tune, 5.0);
        store.applyEdit ({ { muzzle, 0 } }, shooter::EditField::Level, -6.0);
    }

    if (shell >= 0)
    {
        auto file = makeWav (fixtureDir, "shell_drop.wav", 0.28f, 15000);
        store.addFiles (shell, juce::StringArray { file.getFullPathName() });
    }

    store.setPlaylistVolume (0, -2.0f);
    store.setPlaylistPan (0, -0.2f);
    store.setPlaylistVolume (muzzle, -4.0f);

    // Lane 0: four different effect types, so a capture proves several inline
    // cards next to each other in signal order with the + card still visible.
    store.addFxSlot (0, shooter::EffectType::transientShaper);
    store.addFxSlot (0, shooter::EffectType::disperser);
    store.addFxSlot (0, shooter::EffectType::eq3);
    store.addFxSlot (0, shooter::EffectType::saturation);

    if (const auto* slot = store.getFxSlot (0, 0))
        store.setFxParam (0, slot->id, 0, 82.0f);

    if (const auto* slot = store.getFxSlot (0, 1))
        store.setFxParam (0, slot->id, 1, 2600.0f);

    if (const auto* slot = store.getFxSlot (0, 2))
    {
        store.setFxParam (0, slot->id, 2, 5.5f);
        store.setFxParam (0, slot->id, 3, 1500.0f);
        store.setFxParam (0, slot->id, 4, -3.0f);
    }

    if (const auto* slot = store.getFxSlot (0, 3))
        store.setFxParam (0, slot->id, 0, 21.0f);

    // Other lanes are non-empty so the strip visibly follows the active lane:
    // Muzzle has its own chain, Shell is deliberately empty.
    store.addFxSlot (muzzle, shooter::EffectType::comp3);
    store.addFxSlot (muzzle, shooter::EffectType::saturation);

    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());

    if (editor == nullptr)
    {
        std::cout << "SNAPSHOT FAIL no editor" << std::endl;
        return 1;
    }

    auto* shooterEditor = dynamic_cast<shooter::ShooterAudioProcessorEditor*> (editor.get());

    if (shooterEditor == nullptr)
    {
        std::cout << "SNAPSHOT FAIL unexpected editor type" << std::endl;
        return 1;
    }

    if (mode == "min" || mode == "multi-min")
        editor->setSize (1120, 800);
    else
        editor->setSize (1280, 860);

    if (mode == "empty")
    {
        clickLaneHeader (*shooterEditor, shell);
        shooterEditor->selectEntriesForSnapshot ({ { shell, 0 } });
    }
    else if (mode == "multi" || mode == "multi-min")
    {
        clickLaneHeader (*shooterEditor, 0);
        shooterEditor->selectEntriesForSnapshot ({ { 0, 0 }, { 0, 1 }, { 4, 0 } });

        if (const auto* slot = store.getFxSlot (0, 2))
            shooterEditor->selectRackSlotForSnapshot (0, slot->id);
    }
    else
    {
        clickLaneHeader (*shooterEditor, 0);
        shooterEditor->selectEntriesForSnapshot ({ { 0, 0 } });

        if (const auto* slot = store.getFxSlot (0, 0))
            shooterEditor->selectRackSlotForSnapshot (0, slot->id);
    }

    printStripState (*shooterEditor, mode.toRawUTF8());

    auto image = editor->createComponentSnapshot (editor->getLocalBounds());

    output.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream (output.createOutputStream());

    if (stream == nullptr)
    {
        std::cout << "SNAPSHOT FAIL cannot write " << output.getFullPathName() << std::endl;
        return 1;
    }

    juce::PNGImageFormat png;

    if (! png.writeImageToStream (image, *stream))
    {
        std::cout << "SNAPSHOT FAIL png encode" << std::endl;
        return 1;
    }

    stream->flush();

    std::cout << "SNAPSHOT OK " << output.getFullPathName() << " "
              << image.getWidth() << "x" << image.getHeight()
              << " " << mode << std::endl;

    fixtureDir.deleteRecursively();
    return 0;
}
