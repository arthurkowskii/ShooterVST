#include "PluginEditor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>

namespace shooter
{
namespace ui
{
constexpr juce::uint32 background = 0xff141619;
constexpr juce::uint32 panel = 0xff1c2025;
constexpr juce::uint32 panelEdge = 0xff2b3138;
constexpr juce::uint32 cream = 0xfff1eae2;
constexpr juce::uint32 creamEdge = 0xffd8cec4;
constexpr juce::uint32 creamDim = 0xff736c64;
constexpr juce::uint32 creamText = 0xff202327;
constexpr juce::uint32 text = 0xffe8e9ea;
constexpr juce::uint32 dimText = 0xff98a0a8;
constexpr juce::uint32 accent = 0xff5b6cf0;
constexpr juce::uint32 wave = 0xff56c9d8;
constexpr juce::uint32 alert = 0xffe2685b;

juce::Font font (float height, bool bold = false)
{
    auto f = juce::Font (juce::FontOptions (height));
    return bold ? f.boldened() : f;
}

juce::String formatPan (float pan)
{
    if (std::abs (pan) < 0.005f)
        return "C";

    return (pan < 0.0f ? "L " : "R ") + juce::String (juce::roundToInt (std::abs (pan) * 100.0f));
}

juce::String formatDb (float db)
{
    return (db > 0.0f ? "+" : "") + juce::String (db, 1) + " dB";
}

juce::String formatTune (float semitones)
{
    return (semitones > 0.0f ? "+" : "") + juce::String (semitones, 0) + " st";
}

juce::String formatSeconds (double seconds)
{
    return juce::String (seconds, 2) + " s";
}
} // namespace ui

//==============================================================================
WaveformDisplay::WaveformDisplay()
{
    setInterceptsMouseClicks (true, false);
}

void WaveformDisplay::setEmptyMessage (juce::String message)
{
    emptyMessage = std::move (message);

    if (sample == nullptr)
        repaint();
}

void WaveformDisplay::setContent (std::shared_ptr<const Sample> newSample,
                                  const EditSettings* newEdit, int newSelectionCount)
{
    const auto sampleChanged = sample != newSample;

    sample = std::move (newSample);
    selectedCount = newSelectionCount;
    hasEdit = newEdit != nullptr;

    if (newEdit != nullptr)
        edit = *newEdit;

    if (sample == nullptr)
        emptyMessage = selectedCount > 1 ? "Timing handles need a single selection"
                                         : "Select a sample to edit";

    if (sampleChanged)
        rebuildPeaks();

    repaint();
}

void WaveformDisplay::rebuildPeaks()
{
    peaksLeft.clear();
    peaksRight.clear();

    if (sample == nullptr || sample->buffer.getNumSamples() <= 0)
        return;

    const auto frames = sample->buffer.getNumSamples();
    const auto buckets = 1200;
    const auto* leftData = sample->buffer.getReadPointer (0);
    const auto* rightData = sample->buffer.getReadPointer (sample->buffer.getNumChannels() > 1 ? 1 : 0);

    auto build = [frames, buckets] (const float* data, std::vector<juce::Range<float>>& peaks)
    {
        peaks.reserve ((size_t) buckets);

        for (int b = 0; b < buckets; ++b)
        {
            const auto start = (int) ((juce::int64) b * frames / buckets);
            const auto end = juce::jmax (start + 1, (int) ((juce::int64) (b + 1) * frames / buckets));

            float lo = 1.0f, hi = -1.0f;

            for (int i = start; i < end && i < frames; ++i)
            {
                const auto value = juce::jlimit (-1.0f, 1.0f, data[i]);
                lo = juce::jmin (lo, value);
                hi = juce::jmax (hi, value);
            }

            if (hi < lo)
                lo = hi = 0.0f;

            peaks.emplace_back (lo, hi);
        }
    };

    build (leftData, peaksLeft);
    build (rightData, peaksRight);
}

juce::Rectangle<float> WaveformDisplay::getWaveBounds() const
{
    auto inner = getLocalBounds().toFloat().reduced (8.0f);
    inner.removeFromTop (20.0f);

    if (selectedCount > 1)
        return inner;

    return inner;
}

float WaveformDisplay::xForValue (double value, juce::Rectangle<float> wave) const
{
    return wave.getX() + (float) juce::jlimit (0.0, 1.0, value) * wave.getWidth();
}

double WaveformDisplay::valueForX (float x, juce::Rectangle<float> wave) const
{
    if (wave.getWidth() <= 0.0f)
        return 0.0;

    return juce::jlimit (0.0, 1.0, (double) ((x - wave.getX()) / wave.getWidth()));
}

WaveformDisplay::Handle WaveformDisplay::hitHandle (juce::Point<float> position) const
{
    if (! hasEdit || sample == nullptr || selectedCount != 1)
        return Handle::none;

    const auto wave = getWaveBounds();
    const auto startX = xForValue (edit.start, wave);
    const auto endX = xForValue (edit.end, wave);

    const auto startDistance = std::abs (position.x - startX);
    const auto endDistance = std::abs (position.x - endX);

    if (startDistance <= 7.0f && startDistance <= endDistance)
        return Handle::start;

    if (endDistance <= 7.0f)
        return Handle::end;

    return Handle::none;
}

void WaveformDisplay::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (juce::Colour (0xff0d1013));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (juce::Colour (ui::panelEdge));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.0f);

    auto inner = getLocalBounds().reduced (8);
    auto titleArea = inner.removeFromTop (20);
    auto wave = getWaveBounds();

    if (selectedCount > 1)
    {
        g.setColour (juce::Colour (0xff242a30));

        for (int i = 1; i < 4; ++i)
        {
            const auto x = wave.getX() + wave.getWidth() * (float) i / 4.0f;
            g.drawVerticalLine ((int) x, wave.getY(), wave.getBottom());
        }

        g.setColour (juce::Colour (ui::text));
        g.setFont (ui::font (14.0f, true));
        g.drawText (juce::String (selectedCount) + " SAMPLES SELECTED",
                    wave.withHeight (26.0f), juce::Justification::centred, false);
        g.setColour (juce::Colour (ui::dimText));
        g.setFont (ui::font (10.5f));
        g.drawText ("TIMING HANDLES REQUIRE A SINGLE SAMPLE  /  BATCH EDITS CHANGE ONE PARAMETER",
                    wave.withTrimmedTop (26.0f).removeFromTop (20.0f),
                    juce::Justification::centred, false);
        return;
    }

    if (sample == nullptr)
    {
        g.setColour (juce::Colour (ui::dimText));
        g.setFont (ui::font (12.0f));
        g.drawFittedText (emptyMessage, inner, juce::Justification::centred, 2);
        return;
    }

    g.setColour (juce::Colour (ui::wave));
    g.setFont (ui::font (11.5f, true));
    g.drawText (sample->name, titleArea, juce::Justification::centredLeft, true);

    g.setColour (juce::Colour (ui::dimText));
    g.setFont (ui::font (10.0f));
    juce::String details;
    details << (sample->isStereo() ? "STEREO" : "MONO") << "   "
            << juce::String (sample->sourceSampleRate / 1000.0, 1) << " kHz   "
            << juce::String (sample->lengthSeconds(), 2) << " s";
    g.drawText (details, titleArea, juce::Justification::centredRight, true);

    // Grid.
    g.setColour (juce::Colour (0xff242a30));

    for (int i = 1; i < 4; ++i)
    {
        const auto x = wave.getX() + wave.getWidth() * (float) i / 4.0f;
        g.drawVerticalLine ((int) x, wave.getY(), wave.getBottom());
    }

    auto drawChannel = [&] (const std::vector<juce::Range<float>>& peaks, juce::Rectangle<float> area)
    {
        if (peaks.empty() || area.getWidth() <= 0.0f)
            return;

        const auto mid = area.getCentreY();
        g.setColour (juce::Colour (0xff2c343c));
        g.drawHorizontalLine ((int) mid, area.getX(), area.getRight());
        g.setColour (juce::Colour (ui::wave));

        const auto bars = juce::jmax (1, (int) area.getWidth());

        for (int x = 0; x < bars; ++x)
        {
            const auto index = juce::jlimit ((size_t) 0, peaks.size() - 1,
                                             (size_t) ((double) x / (double) bars * (double) peaks.size()));
            const auto range = peaks[index];
            const auto top = mid - range.getEnd() * area.getHeight() * 0.46f;
            const auto bottom = mid - range.getStart() * area.getHeight() * 0.46f;

            g.fillRect (area.getX() + (float) x, top, 1.0f, juce::jmax (1.0f, bottom - top));
        }
    };

    if (sample->isStereo())
    {
        const auto gap = 3.0f;
        auto top = wave.withHeight ((wave.getHeight() - gap) * 0.5f);
        auto bottom = wave.withTrimmedTop (top.getHeight() + gap);
        drawChannel (peaksLeft, top);
        drawChannel (peaksRight, bottom);
    }
    else
    {
        drawChannel (peaksLeft, wave);
    }

    if (! hasEdit)
        return;

    const auto startX = xForValue (edit.start, wave);
    const auto endX = xForValue (edit.end, wave);

    // Dim the parts that will not play.
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    if (startX > wave.getX())
        g.fillRect (juce::Rectangle<float> (wave.getX(), wave.getY(), startX - wave.getX(), wave.getHeight()));
    if (endX < wave.getRight())
        g.fillRect (juce::Rectangle<float> (endX, wave.getY(), wave.getRight() - endX, wave.getHeight()));

    auto drawHandle = [&] (float x, const juce::String& label, bool start)
    {
        g.setColour (juce::Colour (ui::accent));
        g.drawVerticalLine ((int) x, wave.getY(), wave.getBottom());

        juce::Rectangle<float> tab (start ? x : x - 52.0f, wave.getY() + 2.0f, 52.0f, 15.0f);
        tab = tab.constrainedWithin (getLocalBounds().toFloat().reduced (2.0f));
        g.fillRoundedRectangle (tab, 3.0f);
        g.setColour (juce::Colours::white);
        g.setFont (ui::font (9.0f, true));
        g.drawText (label, tab, juce::Justification::centred, false);
    };

    drawHandle (startX, "START", true);
    drawHandle (endX, "END", false);

    const auto seconds = sample->lengthSeconds();
    g.setColour (juce::Colour (ui::wave));
    g.setFont (ui::font (9.5f));
    g.drawText (ui::formatSeconds (edit.start * seconds),
                juce::Rectangle<float> (startX + 4.0f, wave.getBottom() - 14.0f, 70.0f, 12.0f),
                juce::Justification::centredLeft, false);
    g.drawText (ui::formatSeconds (edit.end * seconds),
                juce::Rectangle<float> (endX - 74.0f, wave.getBottom() - 14.0f, 70.0f, 12.0f),
                juce::Justification::centredRight, false);
}

void WaveformDisplay::mouseDown (const juce::MouseEvent& event)
{
    const auto handle = hitHandle (event.position);

    if (handle == Handle::none)
        return;

    draggedHandle = handle;
    dragStart = edit.start;
    dragEnd = edit.end;
}

void WaveformDisplay::mouseDrag (const juce::MouseEvent& event)
{
    if (draggedHandle == Handle::none || sample == nullptr)
        return;

    const auto wave = getWaveBounds();
    const auto value = valueForX (event.position.x, wave);
    const auto minimumGap = juce::jmax (1.0e-5, 1.0 / (double) sample->buffer.getNumSamples());

    if (draggedHandle == Handle::start)
        dragStart = juce::jlimit (0.0, juce::jmax (0.0, dragEnd - minimumGap), value);
    else
        dragEnd = juce::jlimit (juce::jmin (1.0, dragStart + minimumGap), 1.0, value);

    edit.start = dragStart;
    edit.end = dragEnd;

    if (onTrimPreview != nullptr)
        onTrimPreview (dragStart, dragEnd);

    repaint();
}

void WaveformDisplay::mouseUp (const juce::MouseEvent&)
{
    if (draggedHandle == Handle::none)
        return;

    const auto handle = draggedHandle;
    draggedHandle = Handle::none;

    if (onTrimCommit != nullptr)
        onTrimCommit (handle == Handle::start ? EditField::TrimStart : EditField::TrimEnd,
                      handle == Handle::start ? dragStart : dragEnd);
}

void WaveformDisplay::mouseMove (const juce::MouseEvent& event)
{
    const auto over = hitHandle (event.position) != Handle::none;

    if (over != mouseOverHandle)
    {
        mouseOverHandle = over;
        setMouseCursor (over ? juce::MouseCursor::LeftRightResizeCursor
                             : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void WaveformDisplay::mouseExit (const juce::MouseEvent&)
{
    if (mouseOverHandle)
    {
        mouseOverHandle = false;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}


namespace
{
juce::String mixDbText (float db)
{
    if (db <= -59.9f)
        return "-inf";

    return (db > 0.05f ? "+" : "") + juce::String (db, 1);
}

juce::String mixPanText (float pan)
{
    if (std::abs (pan) < 0.005f)
        return "C";

    return (pan < 0.0f ? "L" : "R") + juce::String (juce::roundToInt (std::abs (pan) * 100.0f));
}
} // namespace

//==============================================================================
PlaylistLane::PlaylistLane (int playlistIndex, ShooterAudioProcessorEditor& ownerEditor)
    : owner (ownerEditor), store (ownerEditor.getStore()), index (playlistIndex)
{
    addAndMakeVisible (addButton);
    addAndMakeVisible (clearButton);
    addAndMakeVisible (volumeLabel);
    addAndMakeVisible (panLabel);
    addAndMakeVisible (volumeValue);
    addAndMakeVisible (panValue);
    addAndMakeVisible (volumeSlider);
    addAndMakeVisible (panSlider);

    for (auto* button : { &addButton, &clearButton })
    {
        button->setColour (juce::TextButton::buttonColourId, juce::Colour (0xffe4dbd2));
        button->setColour (juce::TextButton::buttonOnColourId, juce::Colour (ui::accent));
        button->setColour (juce::TextButton::textColourOffId, juce::Colour (ui::creamText));
        button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }

    addButton.setTooltip ("Add audio files to this playlist");
    clearButton.setTooltip ("Remove every sample from this playlist");
    addButton.onClick = [this] { chooseFiles(); };
    clearButton.onClick = [this] { owner.promptClearPlaylist (index); };

    auto configureMixLabel = [this] (juce::Label& label, const juce::String& text)
    {
        addAndMakeVisible (label);
        label.setText (text, juce::dontSendNotification);
        label.setFont (ui::font (8.0f, true));
        label.setJustificationType (juce::Justification::centredLeft);
        label.setColour (juce::Label::textColourId, juce::Colour (ui::creamDim));
        label.setInterceptsMouseClicks (false, false);
    };

    configureMixLabel (volumeLabel, "VOL");
    configureMixLabel (panLabel, "PAN");

    auto configureValue = [this] (juce::Label& label, const juce::String& text)
    {
        addAndMakeVisible (label);
        label.setText (text, juce::dontSendNotification);
        label.setFont (ui::font (9.0f, true));
        label.setJustificationType (juce::Justification::centredRight);
        label.setColour (juce::Label::textColourId, juce::Colour (ui::creamText));
        label.setInterceptsMouseClicks (false, false);
    };

    configureValue (volumeValue, "0.0");
    configureValue (panValue, "C");

    auto configureSlider = [this] (juce::Slider& slider)
    {
        addAndMakeVisible (slider);
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setColour (juce::Slider::trackColourId, juce::Colour (0xff7d7369));
        slider.setColour (juce::Slider::backgroundColourId, juce::Colour (0xffcfc5ba));
        slider.setColour (juce::Slider::thumbColourId, juce::Colour (ui::creamText));
        slider.setWantsKeyboardFocus (false);
    };

    configureSlider (volumeSlider);
    volumeSlider.setRange (-60.0, 12.0, 0.1);
    volumeSlider.setDoubleClickReturnValue (true, 0.0);
    volumeSlider.setTooltip ("Lane volume. 0 dB is unity and the default.");
    volumeSlider.onValueChange = [this]
    {
        if (updatingMix)
            return;

        volumeValue.setText (mixDbText ((float) volumeSlider.getValue()), juce::dontSendNotification);
        commitVolume ((float) volumeSlider.getValue());
    };

    configureSlider (panSlider);
    panSlider.setRange (-1.0, 1.0, 0.01);
    panSlider.setDoubleClickReturnValue (true, 0.0);
    panSlider.setTooltip ("Lane balance. Centre (C) is unity and the default.");
    panSlider.onValueChange = [this]
    {
        if (updatingMix)
            return;

        panValue.setText (mixPanText ((float) panSlider.getValue()), juce::dontSendNotification);
        commitPan ((float) panSlider.getValue());
    };

    setWantsKeyboardFocus (false);
    refreshMixWidgets();
}

juce::Rectangle<int> PlaylistLane::getHeaderBounds() const
{
    return getLocalBounds().withHeight (headerHeight);
}

juce::Rectangle<int> PlaylistLane::getMixBounds() const
{
    auto bounds = getLocalBounds();
    bounds.removeFromTop (headerHeight);
    bounds.removeFromBottom (footerHeight);
    bounds.removeFromBottom (mixHeight);
    return bounds;
}

juce::Rectangle<int> PlaylistLane::getRowsBounds() const
{
    auto bounds = getLocalBounds();
    bounds.removeFromTop (headerHeight);
    bounds.removeFromBottom (footerHeight + mixHeight + 4);
    return bounds.reduced (6, 0);
}

int PlaylistLane::maxScroll() const
{
    const auto contentHeight = store.getNumFiles (index) * rowHeight;
    return juce::jmax (0, contentHeight - getRowsBounds().getHeight());
}

int PlaylistLane::rowAt (juce::Point<int> position) const
{
    const auto rows = getRowsBounds();

    if (! rows.contains (position))
        return -1;

    const auto row = (position.y - rows.getY() + scrollOffset) / rowHeight;
    return row >= 0 && row < store.getNumFiles (index) ? row : -1;
}

void PlaylistLane::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (juce::Colour (dragOver ? 0xfffbf4ec : ui::cream));
    g.fillRoundedRectangle (bounds, 7.0f);
    g.setColour (juce::Colour (ui::creamEdge));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 7.0f, 1.0f);

    auto header = getHeaderBounds().reduced (8, 5);
    auto nameArea = header.removeFromTop (18);

    g.setColour (juce::Colour (ui::creamText));
    g.setFont (ui::font (13.5f, true));
    g.drawText (store.getPlaylistName (index).toUpperCase(), nameArea,
                juce::Justification::centred, true);

    const auto files = store.getNumFiles (index);
    const auto missing = store.getMissingCount (index);
    juce::String status;

    if (store.isCustomPlaylist (index))
        status << "CUSTOM  ·  ";

    status << files << (files == 1 ? " FILE" : " FILES");

    if (missing > 0)
        status << "  /  " << missing << " MISSING";

    g.setColour (juce::Colour (missing > 0 ? ui::alert : ui::creamDim));
    g.setFont (ui::font (9.5f));
    g.drawText (status, header, juce::Justification::centred, true);

    g.setColour (juce::Colour (ui::creamEdge));
    g.drawHorizontalLine (headerHeight, 8.0f, (float) getWidth() - 8.0f);

    auto rows = getRowsBounds();

    g.saveState();
    g.reduceClipRegion (rows);

    const auto count = store.getNumFiles (index);
    const auto visibleRows = rows.getHeight() / rowHeight;

    for (int r = 0; r < juce::jmax (visibleRows, juce::jmin (count, 12)); ++r)
    {
        auto rowBounds = juce::Rectangle<int> (rows.getX(), rows.getY() + r * rowHeight - scrollOffset,
                                               rows.getWidth(), rowHeight);

        if (! rowBounds.intersects (rows))
            continue;

        if (r >= count)
        {
            // Empty ruled lines echo the reference layout without implying content.
            g.setColour (juce::Colour (0xffddd4ca));
            g.drawHorizontalLine (rowBounds.getBottom() - 1, (float) rowBounds.getX(), (float) rowBounds.getRight());
            continue;
        }

        const auto* entry = store.getEntry (index, r);

        if (entry == nullptr)
            continue;

        // Selection is queried through the editor so it stays consistent across lanes.
        const bool isSelected = owner.isEntrySelected ({ index, r });

        if (isSelected)
        {
            g.setColour (juce::Colour (ui::accent).withAlpha (0.14f));
            g.fillRect (rowBounds.reduced (1));
            g.setColour (juce::Colour (ui::accent));
            g.fillRect (rowBounds.removeFromLeft (3).reduced (0, 2));
            g.drawRect (rowBounds.reduced (1), 2);
            g.setFont (ui::font (11.0f, true));
            g.drawText (">", rowBounds.removeFromLeft (11), juce::Justification::centred, false);
        }

        juce::String label;

        if (entry->missing)
            label << "[missing] ";

        label << entry->displayName;

        if (entry->sample != nullptr)
            label << "  " << juce::String (entry->sample->lengthSeconds(), 2) << "s";

        g.setColour (entry->missing ? juce::Colour (ui::alert)
                                    : (isSelected ? juce::Colour (ui::creamText)
                                                  : juce::Colour (0xff5d5750)));
        g.setFont (ui::font (10.5f, isSelected));
        g.drawText (label, rowBounds.reduced (isSelected ? 2 : 4, 0),
                    juce::Justification::centredLeft, true);

        g.setColour (juce::Colour (0xffe2d9cf));
        g.drawHorizontalLine (rowBounds.getBottom() - 1, 8.0f, (float) getWidth() - 8.0f);
    }

    g.restoreState();

    if (count == 0)
    {
        g.setColour (juce::Colour (ui::creamDim));
        g.setFont (ui::font (10.0f));
        g.drawText ("DROP SAMPLES HERE", rows, juce::Justification::centred, false);
    }

    if (maxScroll() > 0)
    {
        const auto track = rows.toFloat().removeFromRight (3.0f);
        const auto visible = (float) rows.getHeight() / (float) (rows.getHeight() + maxScroll());
        const auto thumbHeight = juce::jmax (18.0f, track.getHeight() * visible);
        const auto travel = track.getHeight() - thumbHeight;
        const auto offset = (float) scrollOffset / (float) maxScroll();
        g.setColour (juce::Colour (0xffb9aea3));
        g.fillRoundedRectangle (track.withHeight (thumbHeight).translated (0.0f, travel * offset), 1.5f);
    }

    // Mixer divider: volume/pan sit between the sample rows and the footer.
    auto mix = getMixBounds();
    g.setColour (juce::Colour (ui::creamEdge));
    g.drawHorizontalLine (mix.getY(), 8.0f, (float) getWidth() - 8.0f);
    g.drawHorizontalLine (mix.getBottom(), 8.0f, (float) getWidth() - 8.0f);

    if (dragOver)
    {
        g.setColour (juce::Colour (ui::accent));
        juce::Path border;
        border.addRoundedRectangle (getLocalBounds().toFloat().reduced (1.5f), 7.0f);
        juce::Path dashed;
        const float lengths[] = { 6.0f, 4.0f };
        juce::PathStrokeType (2.0f).createDashedStroke (dashed, border, lengths, 2);
        g.strokePath (dashed, juce::PathStrokeType (2.0f));
    }

    // Which lane the bottom FX strip is editing: outline plus the word FX,
    // never colour alone. The strip header repeats the lane name in text.
    const auto badgeText = getFxOwnershipBadge();

    if (badgeText.isNotEmpty())
    {
        g.setColour (juce::Colour (ui::accent));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 7.0f, 2.0f);

        auto badge = juce::Rectangle<int> (getWidth() - 34, 7, 26, 14);
        g.setColour (juce::Colour (ui::accent));
        g.fillRoundedRectangle (badge.toFloat(), 3.0f);
        g.setColour (juce::Colours::white);
        g.setFont (ui::font (8.5f, true));
        g.drawText (badgeText, badge, juce::Justification::centred, false);
    }
}

void PlaylistLane::resized()
{
    auto bounds = getLocalBounds().reduced (6, 0);
    auto footer = bounds.removeFromBottom (footerHeight);
    auto mix = bounds.removeFromBottom (mixHeight);

    const auto half = footer.getWidth() / 2;
    addButton.setBounds (footer.removeFromLeft (half).reduced (1, 3));
    clearButton.setBounds (footer.reduced (1, 3));

    auto volumeRow = mix.removeFromTop (mixHeight / 2).reduced (0, 1);
    auto panRow = mix.reduced (0, 1);

    auto layoutRow = [] (juce::Rectangle<int> row, juce::Label& label,
                         juce::Slider& slider, juce::Label& value)
    {
        label.setBounds (row.removeFromLeft (23));
        value.setBounds (row.removeFromRight (36));
        slider.setBounds (row.reduced (1, 2));
    };

    layoutRow (volumeRow, volumeLabel, volumeSlider, volumeValue);
    layoutRow (panRow, panLabel, panSlider, panValue);
}

void PlaylistLane::mouseDown (const juce::MouseEvent& event)
{
    // Any click on the lane surface (header, empty body, sample row) points the
    // bottom FX strip at this lane. Child controls (+, CLEAR, VOL, PAN) keep
    // their existing semantics and never reach this handler.
    owner.setActivePlaylist (index);

    if (event.mods.isPopupMenu() && getHeaderBounds().contains (event.getPosition()))
    {
        showHeaderMenu();
        return;
    }

    const auto row = rowAt (event.getPosition());

    if (row < 0 && getRowsBounds().contains (event.getPosition()))
    {
        owner.clearSelection();
        return;
    }

    if (row >= 0)
        owner.laneClicked (index, row, event.mods);
}

void PlaylistLane::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const auto delta = wheel.deltaY != 0.0f ? wheel.deltaY : wheel.deltaX;
    scrollOffset = juce::jlimit (0, maxScroll(), scrollOffset - juce::roundToInt (delta * 120.0f));
    repaint();
}

void PlaylistLane::refreshMixWidgets()
{
    updatingMix = true;

    const auto volume = store.getPlaylistVolumeDb (index);
    const auto pan = store.getPlaylistPan (index);

    volumeSlider.setValue (volume, juce::dontSendNotification);
    panSlider.setValue (pan, juce::dontSendNotification);
    volumeValue.setText (mixDbText (volume), juce::dontSendNotification);
    panValue.setText (mixPanText (pan), juce::dontSendNotification);

    updatingMix = false;
}

void PlaylistLane::commitVolume (float db)
{
    store.setPlaylistVolume (index, db);
}

void PlaylistLane::commitPan (float pan)
{
    store.setPlaylistPan (index, pan);
}

void PlaylistLane::showHeaderMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Add files...");
    menu.addItem (2, "Clear playlist");

    const auto custom = store.isCustomPlaylist (index);

    if (custom)
    {
        menu.addSeparator();
        menu.addItem (3, "Rename playlist...");
        menu.addItem (4, "Remove playlist");
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                        [safe = juce::Component::SafePointer<PlaylistLane> (this)] (int result)
                        {
                            if (safe == nullptr)
                                return;

                            switch (result)
                            {
                                case 1: safe->owner.promptAddFiles (safe->index); break;
                                case 2: safe->owner.promptClearPlaylist (safe->index); break;
                                case 3: safe->owner.promptRenamePlaylist (safe->index); break;
                                case 4: safe->owner.promptRemovePlaylist (safe->index); break;
                                default: break;
                            }
                        });
}

void PlaylistLane::chooseFiles()
{
    owner.promptAddFiles (index);
}

bool PlaylistLane::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& file : files)
        if (PlaylistStore::isSupportedFile (juce::File (file)))
            return true;

    return false;
}

void PlaylistLane::fileDragEnter (const juce::StringArray&, int, int)
{
    dragOver = true;
    repaint();
}

void PlaylistLane::fileDragExit (const juce::StringArray&)
{
    dragOver = false;
    repaint();
}

void PlaylistLane::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    repaint();

    const auto previous = store.getNumFiles (index);

    if (store.addFiles (index, files) > 0)
    {
        owner.selectEntriesForSnapshot ({ { index, previous } });
        scrollOffset = juce::jlimit (0, maxScroll(), previous * rowHeight);
        repaint();
    }
}

void PlaylistLane::refresh()
{
    scrollOffset = juce::jlimit (0, maxScroll(), scrollOffset);
    refreshMixWidgets();
    repaint();
}

juce::String PlaylistLane::getFxOwnershipBadge() const
{
    return owner.getActivePlaylist() == index ? juce::String ("FX") : juce::String();
}

//==============================================================================
//==============================================================================
namespace
{
juce::String formatEffectParam (const EffectParamInfo& info, float value)
{
    const juce::String unit (info.unit);

    if (unit == "%")
        return juce::String (juce::roundToInt (value)) + " %";

    if (unit == "dB")
        return juce::String (value, 1) + " dB";

    if (unit == "Hz")
        return value >= 100.0f ? juce::String (juce::roundToInt (value)) + " Hz"
                               : juce::String (value, 1) + " Hz";

    return juce::String (value, 1);
}
} // namespace

//==============================================================================
int FxDeviceCard::getWidthForType (EffectType type)
{
    const auto numParams = juce::jmax (1, getEffectDescriptor (type).numParams);
    return numParams >= 5 ? wideWidth : minWidth;
}

FxDeviceCard::FxDeviceCard (int playlistIndex, int slotIdToUse,
                            ShooterAudioProcessorEditor& ownerEditor)
    : owner (ownerEditor), store (ownerEditor.getStore()),
      playlist (playlistIndex), slotId (slotIdToUse)
{
    const auto* slot = store.getFxSlotById (playlist, slotId);
    type = slot != nullptr ? slot->type : EffectType::none;

    bypassButton.setTooltip ("Bypass or enable this effect");
    bypassButton.setColour (juce::TextButton::textColourOffId, juce::Colour (ui::text));
    bypassButton.onClick = [this]
    {
        const auto* current = store.getFxSlotById (playlist, slotId);

        if (current != nullptr)
            store.setFxBypass (playlist, slotId, ! current->bypassed);
    };
    addAndMakeVisible (bypassButton);

    earlierButton.setTooltip ("Move this effect earlier in the chain");
    earlierButton.onClick = [this] { store.moveFxSlot (playlist, slotId, -1); };
    addAndMakeVisible (earlierButton);

    laterButton.setTooltip ("Move this effect later in the chain");
    laterButton.onClick = [this] { store.moveFxSlot (playlist, slotId, 1); };
    addAndMakeVisible (laterButton);

    removeButton.setTooltip ("Remove this effect from the chain");
    removeButton.setColour (juce::TextButton::textColourOffId, juce::Colour (ui::alert));
    removeButton.onClick = [this] { store.removeFxSlot (playlist, slotId); };
    addAndMakeVisible (removeButton);

    const auto& descriptor = getEffectDescriptor (type);

    for (int i = 0; i < descriptor.numParams; ++i)
    {
        const auto& info = descriptor.params[(size_t) i];
        auto widget = std::make_unique<ParamWidgets>();
        widget->paramIndex = i;

        widget->title.setText (info.label, juce::dontSendNotification);
        widget->title.setFont (ui::font (9.0f, true));
        widget->title.setJustificationType (juce::Justification::centred);
        widget->title.setColour (juce::Label::textColourId, juce::Colour (ui::dimText));
        widget->title.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (widget->title);

        widget->value.setFont (ui::font (9.5f));
        widget->value.setJustificationType (juce::Justification::centred);
        widget->value.setColour (juce::Label::textColourId, juce::Colour (ui::text));
        widget->value.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (widget->value);

        auto& slider = widget->slider;
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRange ((double) info.minValue, (double) info.maxValue, 0.0);
        slider.setDoubleClickReturnValue (true, (double) info.defaultValue);
        slider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (ui::wave));
        slider.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff39424b));
        slider.setColour (juce::Slider::thumbColourId, juce::Colour (ui::wave));
        slider.setTooltip (juce::String (info.label) + " - drag to change, double-click to reset");
        slider.onValueChange = [this, i] { commitParam (i, params[(size_t) i]->slider.getValue()); };
        addAndMakeVisible (slider);

        params.push_back (std::move (widget));
    }

    refresh();
}

void FxDeviceCard::commitParam (int index, double value)
{
    if (updating)
        return;

    // The store clamps to the descriptor range and publishes once; refresh()
    // then writes the clamped value back without re-notifying.
    store.setFxParam (playlist, slotId, index, (float) value);
}

void FxDeviceCard::refresh()
{
    const auto* slot = store.getFxSlotById (playlist, slotId);

    if (slot == nullptr)
        return;

    bypassed = slot->bypassed;
    bypassButton.setButtonText (bypassed ? "BYP" : "ON");
    bypassButton.setColour (juce::TextButton::buttonColourId,
                            juce::Colour (bypassed ? 0xff232930 : 0xff23454b));
    bypassButton.setColour (juce::TextButton::textColourOffId,
                            juce::Colour (bypassed ? ui::dimText : ui::wave));

    const auto order = store.getFxSlotOrder (playlist, slotId);
    const auto count = store.getNumFxSlots (playlist);
    earlierButton.setEnabled (order > 0);
    laterButton.setEnabled (order >= 0 && order + 1 < count);

    updating = true;

    const auto& descriptor = getEffectDescriptor (type);

    for (size_t i = 0; i < params.size(); ++i)
    {
        auto& widget = *params[i];
        const auto paramIndex = widget.paramIndex;
        const auto value = slot->param (paramIndex);

        widget.slider.setValue ((double) value, juce::dontSendNotification);

        if (paramIndex < descriptor.numParams)
            widget.value.setText (formatEffectParam (descriptor.params[(size_t) paramIndex], value),
                                  juce::dontSendNotification);
    }

    updating = false;
    repaint();
}

juce::Rectangle<int> FxDeviceCard::getHeaderBounds() const
{
    return getLocalBounds().removeFromTop (headerHeight);
}

juce::Rectangle<int> FxDeviceCard::getParamBounds (int index) const
{
    if (! juce::isPositiveAndBelow (index, (int) params.size()))
        return {};

    auto body = getLocalBounds().reduced (8, 6);
    body.removeFromTop (headerHeight);

    if (body.isEmpty())
        return {};

    const int count = (int) params.size();
    const int columns = count >= 5 ? 3 : 2;
    const int rows = (count + columns - 1) / columns;
    constexpr int gap = 6;
    constexpr int maximumRowHeight = 96;
    const auto cellWidth = (body.getWidth() - (columns - 1) * gap) / columns;
    const auto cellHeight = juce::jmin (maximumRowHeight,
                                        (body.getHeight() - (rows - 1) * gap) / rows);
    const auto gridHeight = rows * cellHeight + (rows - 1) * gap;
    const auto top = body.getY() + juce::jmax (0, (body.getHeight() - gridHeight) / 2);

    const auto column = index % columns;
    const auto row = index / columns;

    return juce::Rectangle<int> (body.getX() + column * (cellWidth + gap),
                                 top + row * (cellHeight + gap),
                                 cellWidth, cellHeight);
}

juce::Slider& FxDeviceCard::getParamSlider (int index)
{
    jassert (juce::isPositiveAndBelow (index, (int) params.size()));
    return params[(size_t) index]->slider;
}

juce::Label& FxDeviceCard::getParamValueLabel (int index)
{
    jassert (juce::isPositiveAndBelow (index, (int) params.size()));
    return params[(size_t) index]->value;
}

void FxDeviceCard::resized()
{
    auto header = getHeaderBounds().reduced (6, 4);

    removeButton.setBounds (header.removeFromRight (20));
    header.removeFromRight (3);
    bypassButton.setBounds (header.removeFromRight (36));
    header.removeFromRight (3);
    laterButton.setBounds (header.removeFromRight (20));
    header.removeFromRight (2);
    earlierButton.setBounds (header.removeFromRight (20));

    for (size_t i = 0; i < params.size(); ++i)
    {
        auto cell = getParamBounds ((int) i);

        if (cell.isEmpty())
            continue;

        auto& widget = *params[i];
        widget.title.setBounds (cell.removeFromTop (12));
        widget.value.setBounds (cell.removeFromBottom (13));

        const auto knob = juce::jmin (cell.getWidth() - 4, 58);
        widget.slider.setBounds (cell.withSizeKeepingCentre (knob, juce::jmin (cell.getHeight(), knob)));
    }
}

void FxDeviceCard::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const auto selected = owner.isRackSlotSelected (playlist, slotId);
    const auto hover = isMouseOver (true);

    juce::Path cardShape;
    cardShape.addRoundedRectangle (bounds, 6.0f);

    g.setColour (juce::Colour (0xff171a1e));
    g.fillPath (cardShape);

    // Title bar, clipped to the rounded card so the corners stay clean.
    g.saveState();
    g.reduceClipRegion (cardShape);
    g.setColour (juce::Colour (selected ? 0xff263247 : 0xff1e242a));
    g.fillRect (getHeaderBounds());
    g.setColour (juce::Colour (ui::panelEdge));
    g.fillRect (getHeaderBounds().removeFromBottom (1).toFloat());
    g.restoreState();

    g.setColour (juce::Colour (selected ? ui::accent
                                        : (hover ? 0xff4a545e : ui::panelEdge)));
    g.drawRoundedRectangle (bounds.reduced (0.75f), 6.0f, selected ? 1.8f : 1.0f);

    if (selected)
    {
        g.setColour (juce::Colour (ui::accent));
        g.fillRect (juce::Rectangle<float> (bounds.getX() + 1.0f, bounds.getY() + 8.0f,
                                            3.0f, bounds.getHeight() - 16.0f));
    }

    auto header = getHeaderBounds().reduced (8, 0);
    header.removeFromRight (20 + 3 + 36 + 3 + 20 + 2 + 20 + 4);

    juce::String name;

    if (selected)
        name << "> ";

    name << getEffectDescriptor (type).name;

    // The bypass state is written as ON / BYP by the button, never hue alone.
    g.setColour (juce::Colour (bypassed ? ui::dimText : ui::text));
    g.setFont (ui::font (10.5f, true));
    g.drawText (name, header, juce::Justification::centredLeft, true);

    if (bypassed)
    {
        const auto width = juce::GlyphArrangement::getStringWidthInt (ui::font (10.5f, true), name);
        g.setColour (juce::Colour (ui::dimText));
        g.drawHorizontalLine (header.getCentreY(), (float) header.getX() + 2.0f,
                              (float) header.getX() + (float) juce::jmin (header.getWidth(), width));
    }
}

void FxDeviceCard::mouseDown (const juce::MouseEvent&)
{
    owner.selectRackSlot (playlist, slotId);
}

//==============================================================================
FxAddCard::FxAddCard (ShooterAudioProcessorEditor& ownerEditor) : owner (ownerEditor)
{
    types = { EffectType::transientShaper, EffectType::disperser, EffectType::eq3,
              EffectType::comp3, EffectType::saturation };

    for (size_t i = 0; i < buttons.size(); ++i)
    {
        auto& button = buttons[i];
        button.setButtonText (getEffectDescriptor (types[i]).name);
        button.setTooltip (juce::String ("Append ") + getEffectDescriptor (types[i]).name
                               + " to the active lane chain");
        button.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff26303a));
        button.setColour (juce::TextButton::textColourOffId, juce::Colour (ui::text));
        button.onClick = [this, i] { owner.addEffectToActivePlaylist (types[i]); };
        addAndMakeVisible (button);
    }

    refresh();
}

void FxAddCard::refresh()
{
    chainFull = owner.getStore().getNumFxSlots (owner.getActivePlaylist()) >= maxFxSlots;

    for (auto& button : buttons)
        button.setEnabled (! chainFull);

    repaint();
}

juce::TextButton& FxAddCard::getAddButton (EffectType type)
{
    for (size_t i = 0; i < types.size(); ++i)
        if (types[i] == type)
            return buttons[i];

    return buttons[0];
}

juce::Rectangle<int> FxAddCard::getHeaderBounds() const
{
    return getLocalBounds().removeFromTop (FxDeviceCard::headerHeight);
}

void FxAddCard::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    juce::Path shape;
    shape.addRoundedRectangle (bounds, 6.0f);

    g.setColour (juce::Colour (0xff15181c));
    g.fillPath (shape);

    g.saveState();
    g.reduceClipRegion (shape);
    g.setColour (juce::Colour (0xff20272e));
    g.fillRect (getHeaderBounds());
    g.restoreState();

    g.setColour (juce::Colour (ui::panelEdge));
    g.drawRoundedRectangle (bounds.reduced (0.75f), 6.0f, 1.0f);
    g.drawHorizontalLine (FxDeviceCard::headerHeight, 0.0f, (float) getWidth());

    auto header = getHeaderBounds().reduced (8, 0);
    g.setColour (juce::Colour (ui::wave));
    g.setFont (ui::font (14.0f, true));
    g.drawText ("+", header.removeFromLeft (14), juce::Justification::centredLeft, false);

    g.setColour (juce::Colour (chainFull ? ui::dimText : ui::text));
    g.setFont (ui::font (9.0f, true));
    g.drawText (chainFull ? "CHAIN FULL" : "ADD FX", header, juce::Justification::centredLeft, false);
}

void FxAddCard::resized()
{
    auto body = getLocalBounds().reduced (6, 4);
    body.removeFromTop (FxDeviceCard::headerHeight);

    const auto count = (int) buttons.size();

    if (count == 0 || body.getHeight() <= 0)
        return;

    constexpr int gap = 3;
    const auto cellHeight = juce::jmax (18, (body.getHeight() - (count - 1) * gap) / count);

    for (auto& button : buttons)
    {
        button.setBounds (body.removeFromTop (cellHeight));
        body.removeFromTop (gap);
    }
}

//==============================================================================
FxChainStrip::FxChainStrip (ShooterAudioProcessorEditor& ownerEditor)
    : owner (ownerEditor), store (ownerEditor.getStore()), addCard (ownerEditor)
{
    addAndMakeVisible (titleLabel);
    titleLabel.setText ("FX CHAIN", juce::dontSendNotification);
    titleLabel.setFont (ui::font (10.5f, true));
    titleLabel.setJustificationType (juce::Justification::centredLeft);
    titleLabel.setColour (juce::Label::textColourId, juce::Colour (ui::text));
    titleLabel.setInterceptsMouseClicks (false, false);

    addAndMakeVisible (countLabel);
    countLabel.setFont (ui::font (9.0f));
    countLabel.setJustificationType (juce::Justification::centredRight);
    countLabel.setColour (juce::Label::textColourId, juce::Colour (ui::dimText));
    countLabel.setInterceptsMouseClicks (false, false);

    cardsViewport.setScrollBarsShown (false, true, false, true);
    cardsViewport.setScrollBarThickness (9);
    cardsViewport.setViewedComponent (&cardsContent, false);
    cardsViewport.getHorizontalScrollBar().setColour (juce::ScrollBar::backgroundColourId,
                                                      juce::Colour (0xff14171a));
    cardsViewport.getHorizontalScrollBar().setColour (juce::ScrollBar::thumbColourId,
                                                      juce::Colour (0xff4b5560));
    addAndMakeVisible (cardsViewport);

    cardsContent.addAndMakeVisible (addCard);
}

juce::String FxChainStrip::getHeaderTitleText() const
{
    return titleLabel.getText();
}

void FxChainStrip::refresh()
{
    activePlaylist = owner.getActivePlaylist();
    syncCards();

    if (juce::isPositiveAndBelow (activePlaylist, store.getNumPlaylists()))
    {
        // One compact read-only cue names the lane the strip is editing.
        titleLabel.setText ("FX CHAIN / " + store.getPlaylistName (activePlaylist).toUpperCase(),
                            juce::dontSendNotification);
        countLabel.setText (juce::String (store.getNumFxSlots (activePlaylist))
                                + "/" + juce::String (maxFxSlots)
                                + " INSERTS  ·  SIGNAL LEFT TO RIGHT",
                            juce::dontSendNotification);
    }
    else
    {
        titleLabel.setText ("FX CHAIN / NO PLAYLIST", juce::dontSendNotification);
        countLabel.setText ("NO PLAYLIST", juce::dontSendNotification);
    }

    addCard.refresh();
    repaint();
}

void FxChainStrip::collectRetired()
{
    retiredCards.clear();
}

void FxChainStrip::syncCards()
{
    // Detach cards whose slot vanished or that belong to another lane. They are
    // retired rather than deleted because this can run from the card's own
    // remove-button click; the editor timer frees them on a later message.
    for (int i = (int) cards.size(); --i >= 0;)
    {
        auto& card = *cards[(size_t) i];
        auto drop = card.getPlaylistIndex() != activePlaylist;

        if (! drop)
        {
            const auto* slot = store.getFxSlotById (activePlaylist, card.getSlotId());
            drop = slot == nullptr || slot->type != card.getType();
        }

        if (! drop)
            continue;

        cardsContent.removeChildComponent (&card);
        retiredCards.push_back (std::move (cards[(size_t) i]));
        cards.erase (cards.begin() + i);
    }

    const auto count = store.getNumFxSlots (activePlaylist);

    for (int order = 0; order < count; ++order)
    {
        const auto* slot = store.getFxSlot (activePlaylist, order);

        if (slot == nullptr || getCardForSlot (slot->id) != nullptr)
            continue;

        auto card = std::make_unique<FxDeviceCard> (activePlaylist, slot->id, owner);
        card->setSize (FxDeviceCard::getWidthForType (slot->type), 160);
        cardsContent.addAndMakeVisible (*card);
        cards.push_back (std::move (card));
    }

    std::stable_sort (cards.begin(), cards.end(),
                      [this] (const std::unique_ptr<FxDeviceCard>& a,
                              const std::unique_ptr<FxDeviceCard>& b)
                      {
                          return store.getFxSlotOrder (activePlaylist, a->getSlotId())
                               < store.getFxSlotOrder (activePlaylist, b->getSlotId());
                      });

    for (auto& card : cards)
        card->refresh();

    layoutCards();
}

FxDeviceCard* FxChainStrip::getCard (int order) const
{
    return juce::isPositiveAndBelow (order, (int) cards.size()) ? cards[(size_t) order].get()
                                                                : nullptr;
}

FxDeviceCard* FxChainStrip::getCardForSlot (int slotId) const
{
    for (const auto& card : cards)
        if (card->getSlotId() == slotId)
            return card.get();

    return nullptr;
}

int FxChainStrip::getVisibleCardsWidth() const noexcept
{
    return cardsViewport.getViewWidth();
}

void FxChainStrip::layoutCards()
{
    constexpr int gap = 8;
    constexpr int edge = 6;
    int total = edge;

    for (const auto& card : cards)
        total += FxDeviceCard::getWidthForType (card->getType()) + gap;

    total += FxAddCard::preferredWidth + edge;

    const auto viewWidth = cardsViewport.getWidth();
    const auto needsScroll = total > viewWidth;
    const auto contentHeight = juce::jmax (120, cardsViewport.getHeight() - (needsScroll ? 9 : 0));

    cardsContent.setSize (juce::jmax (total, viewWidth), contentHeight);

    int x = edge;

    for (auto& card : cards)
    {
        const auto width = FxDeviceCard::getWidthForType (card->getType());
        card->setBounds (x, 0, width, contentHeight);
        x += width + gap;
    }

    addCard.setBounds (x, 0, FxAddCard::preferredWidth, contentHeight);
}

void FxChainStrip::revealSlot (int slotId)
{
    layoutCards();

    if (auto* card = getCardForSlot (slotId))
    {
        const auto viewWidth = getVisibleCardsWidth();
        const auto maximum = juce::jmax (0, cardsContent.getWidth() - viewWidth);
        const auto wanted = card->getRight() - viewWidth + 10;
        cardsViewport.setViewPosition (juce::jlimit (0, maximum, wanted), 0);
    }
}

void FxChainStrip::resized()
{
    auto area = getLocalBounds().reduced (8, 6);

    auto header = area.removeFromTop (36);
    const auto titleWidth = juce::jlimit (180, 360, header.getWidth() / 2);
    const auto countWidth = juce::jlimit (160, 300, header.getWidth() / 3);
    titleLabel.setBounds (header.removeFromLeft (titleWidth));
    countLabel.setBounds (header.removeFromRight (countWidth));

    cardsViewport.setBounds (area);
    layoutCards();
}

void FxChainStrip::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (juce::Colour (0xff14171b));
    g.fillRoundedRectangle (bounds, 8.0f);
    g.setColour (juce::Colour (ui::panelEdge));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 8.0f, 1.0f);

    if (cards.empty() && ! cardsViewport.getBounds().isEmpty())
    {
        auto hint = cardsViewport.getBounds();
        auto textArea = hint.withTrimmedLeft (addCard.getRight() + 16).reduced (0, 0);

        if (textArea.getWidth() > 180)
        {
            g.setColour (juce::Colour (ui::dimText));
            g.setFont (ui::font (10.0f, true));
            g.drawText ("EMPTY CHAIN - PICK A TYPE IN + ADD FX",
                        textArea.withSizeKeepingCentre (textArea.getWidth(), 22),
                        juce::Justification::centredLeft, false);
        }
    }
}

//==============================================================================
PresetBar::PresetBar()
{
    addAndMakeVisible (caption);
    addAndMakeVisible (combo);
    addAndMakeVisible (saveButton);
    addAndMakeVisible (loadButton);
    addAndMakeVisible (refreshButton);
    addAndMakeVisible (status);

    caption.setText ("PRESET", juce::dontSendNotification);
    caption.setFont (ui::font (8.5f, true));
    caption.setColour (juce::Label::textColourId, juce::Colour (ui::dimText));

    combo.setTextWhenNothingSelected ("No preset");
    combo.setTooltip ("Saved kits from the internal library. Host presets are separate.");

    status.setFont (ui::font (8.5f));
    status.setColour (juce::Label::textColourId, juce::Colour (ui::dimText));
    status.setJustificationType (juce::Justification::centredLeft);

    for (auto* button : { &saveButton, &loadButton, &refreshButton })
    {
        button->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff262d35));
        button->setColour (juce::TextButton::textColourOffId, juce::Colour (ui::text));
    }

    saveButton.onClick = [this] { if (onSaveAs != nullptr) onSaveAs(); };
    refreshButton.onClick = [this] { if (onRefresh != nullptr) onRefresh(); };
    refreshButton.setTooltip ("Rescan the internal preset folder");
    loadButton.onClick = [this]
    {
        const auto id = combo.getSelectedId();

        if (id > 0 && id <= entries.size() && onLoad != nullptr)
            onLoad (entries[id - 1].file);
    };
}

void PresetBar::setPresets (const juce::Array<PresetInfo>& presets, const juce::String& currentName)
{
    entries = presets;
    combo.clear (juce::dontSendNotification);
    int selected = 0;

    for (int i = 0; i < entries.size(); ++i)
    {
        const auto& info = entries.getReference (i);
        combo.addItem (info.collection + " / " + info.name, i + 1);

        if (info.name == currentName)
            selected = i + 1;
    }

    if (selected > 0)
        combo.setSelectedId (selected, juce::dontSendNotification);
    else
        combo.setText ("No preset", juce::dontSendNotification);

    loadButton.setEnabled (! entries.isEmpty());
}

void PresetBar::setStatus (const juce::String& message, bool isError)
{
    statusIsError = isError;
    status.setText (message, juce::dontSendNotification);
    status.setColour (juce::Label::textColourId,
                      juce::Colour (isError ? ui::alert : ui::dimText));
}

void PresetBar::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff1a1e23));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (juce::Colour (ui::panelEdge));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.0f);
}

void PresetBar::resized()
{
    auto area = getLocalBounds().reduced (8, 4);
    auto top = area.removeFromTop (26);
    caption.setBounds (top.removeFromLeft (44));
    refreshButton.setBounds (top.removeFromRight (78).reduced (2, 0));
    loadButton.setBounds (top.removeFromRight (54).reduced (2, 0));
    saveButton.setBounds (top.removeFromRight (70).reduced (2, 0));
    combo.setBounds (top.reduced (2, 0));
    status.setBounds (area.removeFromTop (16).reduced (2, 0));
}

//==============================================================================
LaneStrip::LaneStrip (ShooterAudioProcessorEditor& ownerEditor)
    : owner (ownerEditor), addTile (ownerEditor)
{
    rebuild();
}

void LaneStrip::rebuild()
{
    lanes.clear();

    for (int i = 0; i < owner.getStore().getNumPlaylists(); ++i)
    {
        auto lane = std::make_unique<PlaylistLane> (i, owner);
        addAndMakeVisible (*lane);
        lanes.push_back (std::move (lane));
    }

    addAndMakeVisible (addTile);
    resized();
}

void LaneStrip::setLaneHeight (int newHeight)
{
    laneHeight = juce::jmax (170, newHeight);
    resized();
}

int LaneStrip::getPreferredWidth() const
{
    constexpr int gap = 8;
    return 8 + (int) lanes.size() * (PlaylistLane::preferredWidth + gap) + 120 + 8;
}

void LaneStrip::resized()
{
    constexpr int gap = 8;
    int x = 8;

    for (auto& lane : lanes)
    {
        lane->setBounds (x, 0, PlaylistLane::preferredWidth, laneHeight);
        x += PlaylistLane::preferredWidth + gap;
    }

    addTile.setBounds (x, 0, 120, laneHeight);
}

void LaneStrip::paint (juce::Graphics&)
{
}

LaneStrip::AddTile::AddTile (ShooterAudioProcessorEditor& ownerEditor) : owner (ownerEditor)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void LaneStrip::AddTile::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (juce::Colour (hover ? 0xfffbf4ec : ui::cream).withAlpha (0.92f));
    g.fillRoundedRectangle (bounds, 7.0f);
    g.setColour (juce::Colour (ui::creamEdge));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 7.0f, 1.0f);

    g.setColour (juce::Colour (ui::creamText));
    g.setFont (ui::font (44.0f));
    g.drawText ("+", bounds.withTrimmedTop (10.0f).withHeight (60.0f),
                juce::Justification::centred, false);
    g.setFont (ui::font (12.0f, true));
    g.drawText ("CUSTOM", bounds.withTrimmedTop (74.0f).removeFromTop (20.0f),
                juce::Justification::centred, false);
}

void LaneStrip::AddTile::mouseUp (const juce::MouseEvent& event)
{
    if (event.mouseWasClicked() && getLocalBounds().contains (event.getPosition()))
        owner.promptAddCustomPlaylist();
}

void LaneStrip::AddTile::mouseEnter (const juce::MouseEvent&)
{
    hover = true;
    repaint();
}

void LaneStrip::AddTile::mouseExit (const juce::MouseEvent&)
{
    hover = false;
    repaint();
}

//==============================================================================
SampleEditorPanel::SampleEditorPanel (PlaylistStore& s) : store (s)
{
    addAndMakeVisible (waveform);
    addAndMakeVisible (selectionLabel);
    addAndMakeVisible (mixedLabel);
    addAndMakeVisible (hintLabel);

    selectionLabel.setFont (ui::font (11.0f, true));
    selectionLabel.setJustificationType (juce::Justification::centredRight);
    selectionLabel.setColour (juce::Label::textColourId, juce::Colour (ui::text));

    mixedLabel.setFont (ui::font (10.5f, true));
    mixedLabel.setJustificationType (juce::Justification::centredLeft);
    mixedLabel.setColour (juce::Label::textColourId, juce::Colour (ui::accent));

    hintLabel.setFont (ui::font (10.0f));
    hintLabel.setJustificationType (juce::Justification::centredLeft);
    hintLabel.setColour (juce::Label::textColourId, juce::Colour (ui::dimText));

    fields = { &tune, &reverse, &pan, &level, &invert, &swap };

    auto configureLabel = [] (juce::Label& label, float height)
    {
        label.setFont (ui::font (height, true));
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, juce::Colour (ui::dimText));
    };

    auto configureSlider = [this, &configureLabel] (FieldWidgets& field, const juce::String& title,
                                                    double minimum, double maximum, double interval,
                                                    juce::Slider::SliderStyle style, EditField editField)
    {
        field.isToggle = false;
        addAndMakeVisible (field.title);
        configureLabel (field.title, 9.5f);
        field.title.setText (title, juce::dontSendNotification);

        addAndMakeVisible (field.slider);
        field.slider.setSliderStyle (style);
        field.slider.setRange (minimum, maximum, interval);
        field.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        field.slider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (ui::wave));
        field.slider.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff39424b));
        field.slider.setColour (juce::Slider::thumbColourId, juce::Colour (ui::wave));
        field.slider.setColour (juce::Slider::trackColourId, juce::Colour (ui::wave));
        field.slider.setColour (juce::Slider::backgroundColourId, juce::Colour (0xff2a323a));
        field.slider.onDragStart = [this]
        {
            sliderDragging = true;
            stopTimer();
        };

        field.slider.onDragEnd = [this, &field, editField]
        {
            sliderDragging = false;

            if (! selection.empty())
                queueEdit (editField, field.slider.getValue());
        };

        field.slider.onValueChange = [this, &field, editField]
        {
            if (selection.empty())
                return;

            // Value feedback while dragging; the store commit waits for
            // mouse-up so a gesture cannot create a snapshot per pixel.
            switch (editField)
            {
                case EditField::Tune:
                    field.value.setText (ui::formatTune ((float) field.slider.getValue()), juce::dontSendNotification);
                    break;
                case EditField::Pan:
                    field.value.setText (ui::formatPan ((float) field.slider.getValue()), juce::dontSendNotification);
                    break;
                case EditField::Level:
                    field.value.setText (ui::formatDb ((float) field.slider.getValue()), juce::dontSendNotification);
                    break;
                default:
                    break;
            }

            if (! sliderDragging)
                queueEdit (editField, field.slider.getValue());
        };

        addAndMakeVisible (field.value);
        configureLabel (field.value, 10.5f);
        field.value.setColour (juce::Label::textColourId, juce::Colour (ui::text));
    };

    configureSlider (tune, "TUNE", -24.0, 24.0, 1.0, juce::Slider::RotaryHorizontalVerticalDrag, EditField::Tune);
    configureSlider (pan, "PAN", -1.0, 1.0, 0.01, juce::Slider::RotaryHorizontalVerticalDrag, EditField::Pan);
    configureSlider (level, "LEVEL", -60.0, 12.0, 0.1, juce::Slider::LinearHorizontal, EditField::Level);
    tune.slider.setDoubleClickReturnValue (true, 0.0);
    pan.slider.setDoubleClickReturnValue (true, 0.0);
    level.slider.setDoubleClickReturnValue (true, 0.0);

    auto configureToggle = [this, &configureLabel] (FieldWidgets& field, const juce::String& title,
                                                    const juce::String& buttonText, EditField editField)
    {
        field.isToggle = true;
        addAndMakeVisible (field.title);
        configureLabel (field.title, 9.5f);
        field.title.setText (title, juce::dontSendNotification);

        addAndMakeVisible (field.toggle);
        field.toggle.setButtonText (buttonText);
        field.toggle.setClickingTogglesState (true);
        field.toggle.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2a323a));
        field.toggle.setColour (juce::TextButton::buttonOnColourId, juce::Colour (ui::accent));
        field.toggle.setColour (juce::TextButton::textColourOffId, juce::Colour (ui::text));
        field.toggle.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        field.toggle.onClick = [this, &field, editField]
        {
            commitToggle (editField, field.toggle.getToggleState() ? 1.0 : 0.0);
        };

        addAndMakeVisible (field.value);
        configureLabel (field.value, 10.5f);
        field.value.setColour (juce::Label::textColourId, juce::Colour (ui::text));
    };

    configureToggle (reverse, "REVERSE", "REVERSE", EditField::Reverse);
    configureToggle (invert, "POLARITY", juce::String::fromUTF8 ("\xc3\x98"), EditField::Invert);
    configureToggle (swap, "CHANNELS", "L/R", EditField::Swap);

    waveform.onTrimCommit = [this] (EditField field, double value)
    {
        if (onEdit != nullptr && ! selection.empty())
            onEdit (field, value);
    };

    waveform.onTrimPreview = [this] (double, double) {};
}

const PlaylistEntry* SampleEditorPanel::entryFor (EntryRef ref) const
{
    return store.getEntry (ref.playlist, ref.row);
}

void SampleEditorPanel::setSelection (const std::vector<EntryRef>& refs)
{
    stopTimer();
    sliderDragging = false;

    for (auto& set : pendingSet)
        set = false;

    selection.clear();

    for (const auto& ref : refs)
        if (entryFor (ref) != nullptr)
            selection.push_back (ref);

    refreshFromSelection();
}

void SampleEditorPanel::queueEdit (EditField field, double value)
{
    const auto index = (size_t) static_cast<int> (field);
    pendingValues[index] = value;
    pendingSet[index] = true;
    startTimer (160);
}

void SampleEditorPanel::timerCallback()
{
    stopTimer();

    for (int i = 0; i < (int) pendingSet.size(); ++i)
    {
        if (! pendingSet[(size_t) i])
            continue;

        pendingSet[(size_t) i] = false;

        if (onEdit != nullptr && ! selection.empty())
            onEdit (static_cast<EditField> (i), pendingValues[(size_t) i]);
    }
}

void SampleEditorPanel::commitToggle (EditField field, double value)
{
    if (onEdit != nullptr && ! selection.empty())
        onEdit (field, value);
}

void SampleEditorPanel::refreshFromSelection()
{
    const auto count = (int) selection.size();

    if (count == 0)
    {
        waveform.setContent (nullptr, nullptr, 0);
        selectionLabel.setText ("NO SELECTION", juce::dontSendNotification);
        mixedLabel.setText ("", juce::dontSendNotification);
        hintLabel.setText ("Select one sample for timing handles, or several for batch parameter edits.",
                           juce::dontSendNotification);

        for (auto* field : fields)
        {
            field->value.setText (juce::String::fromUTF8 ("\xe2\x80\x94"), juce::dontSendNotification);
            field->slider.setValue (0.0, juce::dontSendNotification);
            field->toggle.setToggleState (false, juce::dontSendNotification);
            field->slider.setEnabled (false);
            field->toggle.setEnabled (false);
            field->value.setEnabled (false);
        }

        return;
    }

    for (auto* field : fields)
    {
        field->slider.setEnabled (true);
        field->toggle.setEnabled (true);
        field->value.setEnabled (true);
    }

    selectionLabel.setText (count == 1 ? "1 SAMPLE SELECTED"
                                       : juce::String (count) + " SAMPLES SELECTED",
                            juce::dontSendNotification);

    const PlaylistEntry* single = count == 1 ? entryFor (selection.front()) : nullptr;

    if (single != nullptr)
    {
        if (single->sample != nullptr)
        {
            waveform.setContent (single->sample, &single->edit, 1);
        }
        else
        {
            waveform.setContent (nullptr, &single->edit, 1);
            waveform.setEmptyMessage ("MISSING: " + single->displayName + " (" + single->error + ")");
        }
    }
    else
    {
        waveform.setContent (nullptr, nullptr, count);
    }

    auto editOf = [this] (EntryRef ref)
    {
        const auto* entry = entryFor (ref);
        return entry != nullptr ? entry->edit : EditSettings {};
    };

    auto tuneValue = aggregateValue<float> (selection, [&] (EntryRef r) { return editOf (r).tuneSemitones; });
    auto panValue = aggregateValue<float> (selection, [&] (EntryRef r) { return editOf (r).pan; });
    auto levelValue = aggregateValue<float> (selection, [&] (EntryRef r) { return editOf (r).levelDb; });
    auto reverseValue = aggregateValue<bool> (selection, [&] (EntryRef r) { return editOf (r).reverse; });
    auto invertValue = aggregateValue<bool> (selection, [&] (EntryRef r) { return editOf (r).invert; });
    auto swapValue = aggregateValue<bool> (selection, [&] (EntryRef r) { return editOf (r).swapChannels; });
    auto startValue = aggregateValue<double> (selection, [&] (EntryRef r) { return editOf (r).start; });
    auto endValue = aggregateValue<double> (selection, [&] (EntryRef r) { return editOf (r).end; });

    auto applySlider = [] (FieldWidgets& field, const AggregateValue<float>& aggregate,
                           const juce::String& formatted, double fallback)
    {
        if (aggregate.mixed)
        {
            field.value.setText ("MIXED", juce::dontSendNotification);
            field.slider.setValue (fallback, juce::dontSendNotification);
        }
        else if (aggregate.hasValue)
        {
            field.value.setText (formatted, juce::dontSendNotification);
            field.slider.setValue ((double) aggregate.value, juce::dontSendNotification);
        }
        else
        {
            field.value.setText (juce::String::fromUTF8 ("\xe2\x80\x94"), juce::dontSendNotification);
        }
    };

    applySlider (tune, tuneValue, ui::formatTune (tuneValue.value), 0.0);
    applySlider (pan, panValue, ui::formatPan (panValue.value), 0.0);
    applySlider (level, levelValue, ui::formatDb (levelValue.value), 0.0);

    auto applyToggle = [] (FieldWidgets& field, const AggregateValue<bool>& aggregate,
                           const juce::String& onText, const juce::String& offText)
    {
        if (aggregate.mixed)
        {
            field.value.setText ("MIXED", juce::dontSendNotification);
            field.toggle.setToggleState (false, juce::dontSendNotification);
        }
        else if (aggregate.hasValue)
        {
            field.value.setText (aggregate.value ? onText : offText, juce::dontSendNotification);
            field.toggle.setToggleState (aggregate.value, juce::dontSendNotification);
        }
    };

    applyToggle (reverse, reverseValue, "ON", "OFF");
    applyToggle (invert, invertValue, "INVERTED", "NORMAL");
    applyToggle (swap, swapValue, "SWAPPED", "NORMAL");

    juce::StringArray mixed;
    if (tuneValue.mixed) mixed.add ("TUNE");
    if (panValue.mixed) mixed.add ("PAN");
    if (levelValue.mixed) mixed.add ("LEVEL");
    if (reverseValue.mixed) mixed.add ("REVERSE");
    if (invertValue.mixed) mixed.add ("POLARITY");
    if (swapValue.mixed) mixed.add ("L/R");
    if (startValue.mixed) mixed.add ("START");
    if (endValue.mixed) mixed.add ("END");

    if (! mixed.isEmpty())
        mixedLabel.setText ("MIXED: " + mixed.joinIntoString (" / "), juce::dontSendNotification);
    else if (count > 1)
        mixedLabel.setText ("ALL SELECTED VALUES MATCH", juce::dontSendNotification);
    else
        mixedLabel.setText ("", juce::dontSendNotification);

    if (count > 1)
        hintLabel.setText ("Batch edits change only the control you touch. Timing handles stay hidden while several samples are selected.",
                           juce::dontSendNotification);
    else
        hintLabel.setText ("Drag START / END handles. Edits are non-destructive and apply on the next trigger.",
                           juce::dontSendNotification);
}

void SampleEditorPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (juce::Colour (ui::panel));
    g.fillRoundedRectangle (bounds, 7.0f);
    g.setColour (juce::Colour (ui::panelEdge));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 7.0f, 1.0f);

    g.setColour (juce::Colour (ui::text));
    g.setFont (ui::font (12.0f, true));
    g.drawText ("SAMPLE EDITOR", getLocalBounds().reduced (10, 8).removeFromTop (18),
                juce::Justification::centredLeft, false);
}

void SampleEditorPanel::resized()
{
    auto area = getLocalBounds().reduced (10, 8);
    auto header = area.removeFromTop (18);
    auto heading = header.removeFromLeft (120);
    juce::ignoreUnused (heading);
    selectionLabel.setBounds (header);

    mixedLabel.setBounds (area.removeFromTop (14));
    hintLabel.setBounds (area.removeFromBottom (14));
    area.removeFromBottom (2);

    auto controls = area.removeFromRight (juce::jmin (400, (area.getWidth() * 47) / 100));
    area.removeFromRight (10);
    waveform.setBounds (area);

    controls = controls.reduced (0, 1);
    constexpr int gap = 8;
    const auto cellWidth = (controls.getWidth() - gap * 2) / 3;
    const auto cellHeight = (controls.getHeight() - gap) / 2;

    for (int row = 0; row < 2; ++row)
        for (int column = 0; column < 3; ++column)
        {
            auto cell = juce::Rectangle<int> (controls.getX() + column * (cellWidth + gap),
                                              controls.getY() + row * (cellHeight + gap),
                                              cellWidth, cellHeight);

            auto* field = fields[(size_t) (row * 3 + column)];

            if (field == nullptr)
                continue;

            auto inner = cell.reduced (3, 1);
            field->title.setBounds (inner.removeFromTop (11));
            auto valueArea = inner.removeFromBottom (13);

            if (field->isToggle)
            {
                field->toggle.setBounds (inner.withSizeKeepingCentre (juce::jmin (92, inner.getWidth()), 26));
            }
            else if (field->slider.getSliderStyle() == juce::Slider::LinearHorizontal)
            {
                field->slider.setBounds (inner.withSizeKeepingCentre (inner.getWidth(),
                                                                      juce::jmin (inner.getHeight(), 26)));
            }
            else
            {
                const auto knob = juce::jmin (inner.getWidth(), inner.getHeight(), 46);
                field->slider.setBounds (inner.withSizeKeepingCentre (knob, knob));
            }

            field->value.setBounds (valueArea);
        }
}


//==============================================================================
ShooterAudioProcessorEditor::ShooterAudioProcessorEditor (ShooterAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p), store (p.getStore()),
      sampleEditor (p.getStore()), fxChain (*this), presetBar()
{
    lookAndFeel.setColourScheme (juce::LookAndFeel_V4::getDarkColourScheme());
    lookAndFeel.setColour (juce::ResizableWindow::backgroundColourId, juce::Colour (ui::background));
    lookAndFeel.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff232a32));
    lookAndFeel.setColour (juce::TextButton::buttonOnColourId, juce::Colour (ui::accent));
    lookAndFeel.setColour (juce::TextButton::textColourOffId, juce::Colour (ui::text));
    lookAndFeel.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    lookAndFeel.setColour (juce::Slider::thumbColourId, juce::Colour (ui::wave));
    lookAndFeel.setColour (juce::Slider::trackColourId, juce::Colour (0xff3c4551));
    lookAndFeel.setColour (juce::Slider::backgroundColourId, juce::Colour (0xff262d35));
    lookAndFeel.setColour (juce::Slider::textBoxTextColourId, juce::Colour (ui::text));
    lookAndFeel.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff14181d));
    lookAndFeel.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (ui::panelEdge));
    lookAndFeel.setColour (juce::Label::textColourId, juce::Colour (ui::dimText));

    setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (presetBar);
    presetBar.onSaveAs = [this] { promptSavePreset(); };
    presetBar.onLoad = [this] (const juce::File& file) { loadPresetFile (file); };
    presetBar.onRefresh = [this]
    {
        refreshPresetList();
        presetBar.setStatus ("Library refreshed", false);
    };

    addAndMakeVisible (laneViewport);
    laneViewport.setScrollBarsShown (false, true);
    laneViewport.setScrollBarThickness (10);
    laneViewport.setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff4b5560));
    laneViewport.getHorizontalScrollBar().setColour (juce::ScrollBar::backgroundColourId,
                                                     juce::Colour (0xff14171a));
    laneViewport.getHorizontalScrollBar().setColour (juce::ScrollBar::thumbColourId,
                                                     juce::Colour (0xff4b5560));

    addAndMakeVisible (fxChain);
    addAndMakeVisible (sampleEditor);
    sampleEditor.onEdit = [this] (EditField field, double value) { applySelectionEdit (field, value); };

    addAndMakeVisible (repeatButton);
    repeatButton.setClickingTogglesState (true);
    repeatButton.setTooltip ("On: holding a note repeats hits at the repeat rate. Off: one hit per note, tails always finish.");
    repeatAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.getValueTreeState(), ShooterAudioProcessor::holdRepeatId, repeatButton);

    addAndMakeVisible (rateLabel);
    rateLabel.setText ("REPEAT RATE", juce::dontSendNotification);
    rateLabel.setFont (ui::font (10.5f, true));
    rateLabel.setJustificationType (juce::Justification::centredLeft);

    addAndMakeVisible (rateSlider);
    rateSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    rateSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 68, 18);
    rateSlider.setTextValueSuffix (" Hz");
    rateSlider.setNumDecimalPlacesToDisplay (1);
    rateAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processor.getValueTreeState(), ShooterAudioProcessor::rateId, rateSlider);

    addAndMakeVisible (gainLabel);
    gainLabel.setText ("GAIN", juce::dontSendNotification);
    gainLabel.setFont (ui::font (10.5f, true));
    gainLabel.setJustificationType (juce::Justification::centredLeft);

    addAndMakeVisible (gainSlider);
    gainSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    gainSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 18);
    gainSlider.setTextValueSuffix (" dB");
    gainSlider.setNumDecimalPlacesToDisplay (1);
    gainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processor.getValueTreeState(), ShooterAudioProcessor::gainId, gainSlider);

    addAndMakeVisible (footerLabel);
    footerLabel.setFont (ui::font (10.5f));
    footerLabel.setJustificationType (juce::Justification::centredLeft);

    rebuildLanes();
    resolveActivePlaylist();
    fxChain.refresh();
    store.onChanged = [this] { refreshAll(); };

    setResizable (true, true);
    setResizeLimits (1120, 800, 1920, 1200);
    setSize (1280, 860);

    selection.setLaneRowCounts (laneRowCounts());
    lastPlaylistCount = store.getNumPlaylists();

    refreshPresetList();
    updateHeaderState();
    updateSelectionUI();
    startTimerHz (5);
}

ShooterAudioProcessorEditor::~ShooterAudioProcessorEditor()
{
    stopTimer();
    store.onChanged = nullptr;
    setLookAndFeel (nullptr);
}

void ShooterAudioProcessorEditor::paint (juce::Graphics& g)
{
    juce::ColourGradient gradient (juce::Colour (0xff191c20), 0.0f, 0.0f,
                                   juce::Colour (0xff0e1013), 0.0f, (float) getHeight(), false);
    g.setGradientFill (gradient);
    g.fillAll();

    auto header = getLocalBounds().reduced (18, 0).removeFromTop (82);

    g.setColour (juce::Colour (ui::text));
    g.setFont (ui::font (24.0f, true));
    g.drawText ("SHOOTER KIT", header.removeFromTop (38).withTrimmedTop (9),
                juce::Justification::bottomLeft, false);

    g.setColour (juce::Colour (ui::dimText));
    g.setFont (ui::font (10.5f));
    g.drawText ("CUSTOM-PLAYLIST SHOT DESIGNER  /  VST3 INSTRUMENT  /  V0.3.2",
                header.removeFromTop (16), juce::Justification::topLeft, false);

    auto line = getLocalBounds().reduced (18, 0).removeFromTop (82).removeFromBottom (2);
    g.setColour (juce::Colour (ui::panelEdge));
    g.fillRect (line);
}

void ShooterAudioProcessorEditor::resized()
{
    auto bounds = getLocalBounds();
    auto header = bounds.removeFromTop (82);
    auto footer = bounds.removeFromBottom (26).reduced (18, 0);

    footerLabel.setBounds (footer);

    auto headerInner = header.reduced (18, 8);
    auto controls = headerInner.removeFromRight (430);

    controls.removeFromTop (8);
    repeatButton.setBounds (controls.removeFromRight (150).withSizeKeepingCentre (150, 28));
    controls.removeFromRight (12);
    auto gainArea = controls.removeFromRight (112);
    gainLabel.setBounds (gainArea.removeFromTop (14));
    gainSlider.setBounds (gainArea.removeFromTop (24));
    controls.removeFromRight (12);
    auto rateArea = controls.removeFromRight (156);
    rateLabel.setBounds (rateArea.removeFromTop (14));
    rateSlider.setBounds (rateArea.removeFromTop (24));

    headerInner.removeFromLeft (300);
    presetBar.setBounds (headerInner.reduced (0, 1));

    auto content = bounds.reduced (14, 8);

    // Bottom-up: FX device strip at the very bottom, compact sample editor
    // above it, playlist lanes keep the remaining height.
    const auto fxHeight = juce::jlimit (238, 296,
                                        juce::roundToInt ((float) content.getHeight() * 0.36f));
    auto fxArea = content.removeFromBottom (fxHeight);
    content.removeFromBottom (8);

    const auto editorHeight = juce::jlimit (172, 208,
                                            juce::roundToInt ((float) content.getHeight() * 0.44f));
    auto editorArea = content.removeFromBottom (editorHeight);
    content.removeFromBottom (8);

    laneViewport.setBounds (content);
    sampleEditor.setBounds (editorArea);
    fxChain.setBounds (fxArea);

    if (laneStrip != nullptr)
    {
        const auto stripHeight = juce::jmax (200, laneViewport.getHeight() - 11);
        laneStrip->setLaneHeight (stripHeight);
        laneStrip->setSize (juce::jmax (laneViewport.getWidth(), laneStrip->getPreferredWidth()),
                            stripHeight);
    }
}

void ShooterAudioProcessorEditor::timerCallback()
{
    updateHeaderState();
    fxChain.collectRetired();
    processor.getEngine().collectGarbage();
}

juce::String ShooterAudioProcessorEditor::structureSignature() const
{
    juce::String signature;

    for (int i = 0; i < store.getNumPlaylists(); ++i)
        signature << i << ":" << store.getLaneId (i) << ":" << store.getPlaylistName (i)
                  << ":" << (store.isCustomPlaylist (i) ? "c" : "d") << ";";

    return signature;
}

std::vector<int> ShooterAudioProcessorEditor::laneRowCounts() const
{
    std::vector<int> counts;

    for (int i = 0; i < store.getNumPlaylists(); ++i)
        counts.push_back (store.getNumFiles (i));

    return counts;
}

std::vector<EntryRef> ShooterAudioProcessorEditor::selectedRefs() const
{
    return selection.getSelected();
}

void ShooterAudioProcessorEditor::rebuildLanes()
{
    laneViewport.setViewedComponent (nullptr, false);
    laneStrip = std::make_unique<LaneStrip> (*this);
    laneViewport.setViewedComponent (laneStrip.get(), false);
    resized();
}

void ShooterAudioProcessorEditor::refreshAll()
{
    const auto count = store.getNumPlaylists();
    const auto signature = structureSignature();
    const auto structureChanged = signature != lastStructure;

    if (count != lastPlaylistCount)
    {
        // Playlist indices shifted: stale selection refs would point at the
        // wrong samples, so start clean. The active chain follows lane ids.
        selection.clear();
        lastPlaylistCount = count;
    }

    if (structureChanged)
    {
        lastStructure = signature;
        resolveActivePlaylist();
        rebuildLanes();
    }
    else if (laneStrip != nullptr)
    {
        laneStrip->resized();
    }

    if (activePlaylist < 0 || activePlaylist >= count)
        resolveActivePlaylist();

    if (selectedRackPlaylist >= 0
        && (selectedRackPlaylist >= count
            || store.getFxSlotById (selectedRackPlaylist, selectedRackSlot) == nullptr))
    {
        selectedRackPlaylist = -1;
        selectedRackSlot = -1;
    }

    selection.setLaneRowCounts (laneRowCounts());

    if (laneStrip != nullptr)
        for (auto& lane : laneStrip->getLanes())
            lane->refresh();

    fxChain.refresh();

    updateSelectionUI();
    updateHeaderState();
    repaint();
}

void ShooterAudioProcessorEditor::resolveActivePlaylist()
{
    const auto count = store.getNumPlaylists();

    if (count <= 0)
    {
        activePlaylist = -1;
        activeLaneId = -1;
        return;
    }

    if (activeLaneId >= 0)
        for (int i = 0; i < count; ++i)
            if (store.getLaneId (i) == activeLaneId)
            {
                activePlaylist = i;
                return;
            }

    // The edited lane disappeared (removed or replaced by a preset): fall back
    // to the first lane. The selector label and the lane badge both update, so
    // this is never a silent retarget.
    activePlaylist = 0;
    activeLaneId = store.getLaneId (activePlaylist);
}

void ShooterAudioProcessorEditor::setActivePlaylist (int playlist)
{
    if (! juce::isPositiveAndBelow (playlist, store.getNumPlaylists()))
        return;

    const auto laneId = store.getLaneId (playlist);

    if (playlist == activePlaylist && laneId == activeLaneId)
        return;

    activePlaylist = playlist;
    activeLaneId = laneId;
    selectedRackPlaylist = -1;
    selectedRackSlot = -1;

    fxChain.refresh();

    if (laneStrip != nullptr)
        for (auto& lane : laneStrip->getLanes())
            lane->repaint();

    updateSelectionUI();
    repaint();
}

void ShooterAudioProcessorEditor::updateSelectionUI()
{
    sampleEditor.setSelection (selectedRefs());

    if (laneStrip != nullptr)
        for (auto& lane : laneStrip->getLanes())
            lane->repaint();

    juce::String fx;
    fx << "   |   FX: " << store.getPlaylistName (activePlaylist)
       << " " << store.getNumFxSlots (activePlaylist) << "/" << maxFxSlots;

    if (selectedRackPlaylist >= 0)
    {
        const auto* slot = store.getFxSlotById (selectedRackPlaylist, selectedRackSlot);

        if (slot != nullptr)
            fx << " · SELECTED " << getEffectDescriptor (slot->type).name;
    }

    const auto count = selection.getCount();
    footerLabel.setText (
        juce::String (store.getNumPlaylists()) + " playlists (4 fixed + custom, max 16)   |   "
            + (count == 0 ? juce::String ("Click a sample; Shift selects a range, Ctrl toggles entries across lanes.")
                          : juce::String (count) + (count == 1 ? " sample selected." : " samples selected."))
            + fx
            + "   |   Edits are per entry, non-destructive and apply on the next trigger.",
        juce::dontSendNotification);
}

void ShooterAudioProcessorEditor::updateHeaderState()
{
    const auto isRepeating = *processor.getValueTreeState().getRawParameterValue (ShooterAudioProcessor::holdRepeatId) > 0.5f;
    const auto wanted = isRepeating ? juce::String ("Hold: Repeat") : juce::String ("Hold: One-shot");

    if (repeatButton.getButtonText() != wanted)
        repeatButton.setButtonText (wanted);
}

void ShooterAudioProcessorEditor::laneClicked (int playlist, int row, juce::ModifierKeys modifiers)
{
    // Clicking a lane sample also chooses that lane's chain for the bottom strip.
    setActivePlaylist (playlist);
    selection.setLaneRowCounts (laneRowCounts());
    selection.click ({ playlist, row }, modifiers.isCtrlDown() || modifiers.isCommandDown(),
                     modifiers.isShiftDown());
    updateSelectionUI();
}

void ShooterAudioProcessorEditor::clearSelection()
{
    selection.clear();
    updateSelectionUI();
}

void ShooterAudioProcessorEditor::applySelectionEdit (EditField field, double value)
{
    store.applyEdit (selectedRefs(), field, value);
    updateSelectionUI();
}

void ShooterAudioProcessorEditor::selectEntriesForSnapshot (const std::vector<EntryRef>& refs)
{
    selection.setLaneRowCounts (laneRowCounts());
    selection.setSelection (refs);
    updateSelectionUI();
}

PlaylistLane* ShooterAudioProcessorEditor::getLaneForPlaylist (int playlist) const
{
    if (laneStrip == nullptr
        || ! juce::isPositiveAndBelow (playlist, (int) laneStrip->getLanes().size()))
        return nullptr;

    return laneStrip->getLanes()[(size_t) playlist].get();
}

void ShooterAudioProcessorEditor::selectRackSlot (int playlist, int slotId)
{
    if (slotId < 0 || store.getFxSlotById (playlist, slotId) == nullptr)
    {
        selectedRackPlaylist = -1;
        selectedRackSlot = -1;
    }
    else
    {
        selectedRackPlaylist = playlist;
        selectedRackSlot = slotId;
    }

    fxChain.repaint();
    updateSelectionUI();
}

void ShooterAudioProcessorEditor::selectRackSlotForSnapshot (int playlist, int slotId)
{
    selectRackSlot (playlist, slotId);
}

bool ShooterAudioProcessorEditor::addEffectToActivePlaylist (EffectType type)
{
    if (! juce::isPositiveAndBelow (activePlaylist, store.getNumPlaylists()))
        return false;

    if (! store.addFxSlot (activePlaylist, type))
        return false;

    const auto order = store.getNumFxSlots (activePlaylist) - 1;
    const auto* slot = store.getFxSlot (activePlaylist, order);

    if (slot != nullptr)
    {
        selectedRackPlaylist = activePlaylist;
        selectedRackSlot = slot->id;
        fxChain.revealSlot (slot->id);
        updateSelectionUI();
    }

    return true;
}

void ShooterAudioProcessorEditor::refreshPresetList()
{
    presetBar.setPresets (processor.getPresetLibrary().scan(), processor.getCurrentPresetName());
}

void ShooterAudioProcessorEditor::promptSavePreset()
{
    auto* window = new juce::AlertWindow ("Save preset",
                                          "Samples are referenced by path, not copied. Saving never overwrites an existing preset by default.",
                                          juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", processor.getCurrentPresetName() == "No preset"
                                       ? juce::String ("Combat Kit") : processor.getCurrentPresetName());
    window->addTextEditor ("collection", "User");
    window->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    auto safe = juce::Component::SafePointer<ShooterAudioProcessorEditor> (this);

    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe, window] (int result)
        {
            if (safe == nullptr || result != 1)
                return;

            const auto name = window->getTextEditorContents ("name").trim();
            const auto collection = window->getTextEditorContents ("collection").trim();

            if (name.isEmpty())
            {
                safe->presetBar.setStatus ("Preset name is empty", true);
                return;
            }

            const auto saved = safe->processor.savePreset (
                collection.isEmpty() ? juce::String ("User") : collection, name, false);

            if (saved.wasOk())
            {
                safe->refreshPresetList();
                safe->presetBar.setStatus ("Saved " + name, false);
                safe->footerLabel.setText ("Preset saved to the internal library: " + name,
                                           juce::dontSendNotification);
            }
            else
            {
                safe->presetBar.setStatus (saved.getErrorMessage(), true);
            }
        }), true);
}

void ShooterAudioProcessorEditor::loadPresetFile (const juce::File& file)
{
    const auto loaded = processor.loadPreset (file);

    if (loaded.failed())
    {
        presetBar.setStatus ("Load failed: " + loaded.getErrorMessage(), true);
        return;
    }

    selection.clear();
    selectedRackPlaylist = -1;
    selectedRackSlot = -1;
    lastStructure.clear();
    refreshAll();
    refreshPresetList();
    presetBar.setStatus ("Loaded " + file.getFileNameWithoutExtension(), false);
    footerLabel.setText ("Loaded preset: " + file.getFileNameWithoutExtension()
                             + "   |   Missing samples stay marked [missing].",
                         juce::dontSendNotification);
}

void ShooterAudioProcessorEditor::promptAddFiles (int playlist)
{
    auto chooser = std::make_shared<juce::FileChooser> (
        "Add audio files to " + store.getPlaylistName (playlist), juce::File(),
        "*.wav;*.aif;*.aiff;*.flac;*.ogg");

    auto safe = juce::Component::SafePointer<ShooterAudioProcessorEditor> (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode
                              | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [safe, chooser, playlist] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr)
                                  return;

                              const auto results = fc.getResults();
                              juce::StringArray paths;

                              for (const auto& file : results)
                                  paths.add (file.getFullPathName());

                              if (paths.isEmpty())
                                  return;

                              const auto previous = safe->store.getNumFiles (playlist);

                              if (safe->store.addFiles (playlist, paths) > 0)
                                  safe->selectEntriesForSnapshot ({ { playlist, previous } });
                          });
}

void ShooterAudioProcessorEditor::promptClearPlaylist (int playlist)
{
    auto safe = juce::Component::SafePointer<ShooterAudioProcessorEditor> (this);
    const auto name = store.getPlaylistName (playlist);

    juce::AlertWindow::showAsync (
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle ("Clear playlist")
            .withMessage ("Remove every sample from \"" + name + "\"? The files on disk are not touched.")
            .withButton ("Clear", 1)
            .withButton ("Cancel", 0)
            .withAssociatedComponent (this),
        [safe, playlist] (int result)
        {
            if (safe != nullptr && result == 1)
                safe->store.clear (playlist);
        });
}

void ShooterAudioProcessorEditor::showNameDialog (const juce::String& title, const juce::String& initial,
                                                  std::function<void (const juce::String&)> onAccept)
{
    auto* window = new juce::AlertWindow (title, "Playlist name", juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", initial);
    window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    auto safe = juce::Component::SafePointer<ShooterAudioProcessorEditor> (this);

    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe, window, accept = std::move (onAccept)] (int result)
        {
            if (safe != nullptr && result == 1)
                accept (window->getTextEditorContents ("name"));
        }), true);
}

void ShooterAudioProcessorEditor::promptAddCustomPlaylist()
{
    if (store.getNumPlaylists() >= maxPlaylists)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                "Playlist limit",
                                                "Shooter Kit supports 16 playlists (the four defaults plus 12 custom).",
                                                "OK", this);
        return;
    }

    const auto suggestion = "Custom " + juce::String (store.getNumPlaylists() - numDefaultPlaylists + 1);
    auto safe = juce::Component::SafePointer<ShooterAudioProcessorEditor> (this);

    showNameDialog ("New custom playlist", suggestion, [safe] (const juce::String& name)
    {
        if (safe == nullptr)
            return;

        const auto index = safe->store.addCustomPlaylist (name);

        if (index >= 0)
        {
            safe->rebuildLanes();
            safe->laneViewport.setViewPosition (juce::jmax (0, safe->laneStrip->getWidth() - safe->laneViewport.getWidth()), 0);
        }
    });
}

void ShooterAudioProcessorEditor::promptRenamePlaylist (int playlist)
{
    if (! store.isCustomPlaylist (playlist))
        return;

    auto safe = juce::Component::SafePointer<ShooterAudioProcessorEditor> (this);

    showNameDialog ("Rename playlist", store.getPlaylistName (playlist),
                    [safe, playlist] (const juce::String& name)
                    {
                        if (safe != nullptr)
                            safe->store.renamePlaylist (playlist, name);
                    });
}

void ShooterAudioProcessorEditor::promptRemovePlaylist (int playlist)
{
    if (! store.isCustomPlaylist (playlist))
        return;

    auto safe = juce::Component::SafePointer<ShooterAudioProcessorEditor> (this);
    const auto name = store.getPlaylistName (playlist);

    juce::AlertWindow::showAsync (
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle ("Remove playlist")
            .withMessage ("Remove the custom playlist \"" + name + "\" and its sample list? Files on disk are not touched.")
            .withButton ("Remove", 1)
            .withButton ("Cancel", 0)
            .withAssociatedComponent (this),
        [safe, playlist] (int result)
        {
            if (safe != nullptr && result == 1)
                safe->store.removePlaylist (playlist);
        });
}

} // namespace shooter
