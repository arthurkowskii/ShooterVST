#include "PluginEditor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>

namespace shooter
{
namespace ui
{
constexpr juce::uint32 canvas = 0xff27292b;
constexpr juce::uint32 frameTop = 0xffd8d7d5;
constexpr juce::uint32 frameBottom = 0xffc5c4c3;
constexpr juce::uint32 panelTop = 0xffececee;
constexpr juce::uint32 panelBottom = 0xffdedee1;
constexpr juce::uint32 panelEdge = 0xffbcbcc0;
constexpr juce::uint32 window = 0xfffafafa;
constexpr juce::uint32 windowEdge = 0xffb0b1b7;
constexpr juce::uint32 windowLine = 0xff25262a;
constexpr juce::uint32 ink = 0xff202329;
constexpr juce::uint32 heading = 0xff111317;
constexpr juce::uint32 dim = 0xff4a5059;
constexpr juce::uint32 faint = 0xff5b6069;
constexpr juce::uint32 border = 0xffb7bdc4;
constexpr juce::uint32 borderStrong = 0xff898b91;
constexpr juce::uint32 control = 0xffe7e8ec;
constexpr juce::uint32 pressed = 0xff303034;
constexpr juce::uint32 plateTop = 0xff222325;
constexpr juce::uint32 plateBottom = 0xff101113;
constexpr juce::uint32 coral = 0xfffb7973;
constexpr juce::uint32 alert = 0xff7d2420;
constexpr juce::uint32 track = 0xffaeb0b7;
constexpr juce::uint32 trackActive = 0xff4a4e56;
constexpr juce::uint32 trayTop = 0xffecedef;
constexpr juce::uint32 trayBottom = 0xffd7dbe0;
constexpr juce::uint32 block = 0xffc5c5c8;
} // namespace ui

namespace
{
juce::Font regular (float height)
{
    return juce::Font (juce::FontOptions ("Satoshi", "Regular", height));
}

juce::Font medium (float height)
{
    return juce::Font (juce::FontOptions ("Satoshi", "Medium", height));
}

juce::Font bold (float height)
{
    return juce::Font (juce::FontOptions ("Satoshi", "Bold", height));
}

juce::Font black (float height)
{
    return juce::Font (juce::FontOptions ("Satoshi", "Black", height));
}

juce::Font mono (float height, bool useBold = false)
{
    return juce::Font (juce::FontOptions ("DejaVu Sans Mono", useBold ? "Bold" : "Book", height));
}

juce::String formatDbShort (float db)
{
    if (db <= -59.9f)
        return "-inf";

    auto text = juce::String (db, 1);

    if (text.endsWith (".0"))
        text = text.dropLastCharacters (2);

    return (db > 0.05f ? "+" : "") + text + " dB";
}

juce::String formatPan (float pan)
{
    if (std::abs (pan) < 0.005f)
        return "C";

    return (pan < 0.0f ? "L " : "R ") + juce::String (juce::roundToInt (std::abs (pan) * 100.0f));
}

juce::String formatTune (float semitones)
{
    auto text = juce::String (semitones, 0);
    return (semitones > 0.0f ? "+" : "") + text + " st";
}

juce::String formatSeconds (double seconds)
{
    if (seconds <= 0.0)
        return "0.0 s";

    const int decimals = seconds < 0.5 ? 3 : (seconds < 10.0 ? 1 : 0);
    return juce::String (seconds, decimals) + " s";
}

juce::String formatRate (float hz)
{
    return juce::String (hz, 2) + " Hz";
}

void fillPanel (juce::Graphics& g, juce::Rectangle<float> bounds, float radius)
{
    juce::ColourGradient gradient (juce::Colour (ui::panelTop), bounds.getX(), bounds.getY(),
                                   juce::Colour (ui::panelBottom), bounds.getX(), bounds.getBottom(),
                                   false);
    g.setGradientFill (gradient);
    g.fillRoundedRectangle (bounds, radius);

    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.drawHorizontalLine ((int) bounds.getY() + 1, bounds.getX() + radius,
                          bounds.getRight() - radius);

    g.setColour (juce::Colour (ui::panelEdge).withAlpha (0.85f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), radius, 1.0f);
}

void drawWaveGlyph (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
{
    juce::Path path;
    path.startNewSubPath (area.getX(), area.getCentreY());
    path.lineTo (area.getX() + area.getWidth() * 0.18f, area.getCentreY());
    path.lineTo (area.getX() + area.getWidth() * 0.28f, area.getCentreY() - area.getHeight() * 0.28f);
    path.lineTo (area.getX() + area.getWidth() * 0.40f, area.getCentreY() + area.getHeight() * 0.42f);
    path.lineTo (area.getX() + area.getWidth() * 0.54f, area.getCentreY() - area.getHeight() * 0.62f);
    path.lineTo (area.getX() + area.getWidth() * 0.68f, area.getCentreY() + area.getHeight() * 0.30f);
    path.lineTo (area.getX() + area.getWidth() * 0.80f, area.getCentreY() - area.getHeight() * 0.18f);
    path.lineTo (area.getRight(), area.getCentreY());

    g.setColour (colour);
    g.strokePath (path, juce::PathStrokeType (1.1f, juce::PathStrokeType::curved,
                                              juce::PathStrokeType::rounded));
}

void drawEffectIcon (juce::Graphics& g, EffectType type, juce::Rectangle<float> area,
                     juce::Colour colour)
{
    const auto x = area.getX();
    const auto y = area.getY();
    const auto w = area.getWidth();
    const auto h = area.getHeight();
    const auto mid = area.getCentreY();

    juce::Path path;
    g.setColour (colour);

    switch (type)
    {
        case EffectType::transientShaper:
        {
            path.startNewSubPath (x, mid);
            path.lineTo (x + w * 0.12f, mid);
            path.lineTo (x + w * 0.18f, y + h * 0.22f);
            path.lineTo (x + w * 0.26f, y + h * 0.78f);
            path.lineTo (x + w * 0.34f, y + h * 0.36f);
            path.lineTo (x + w * 0.44f, y + h * 0.64f);
            path.lineTo (x + w * 0.54f, y + h * 0.44f);
            path.lineTo (x + w * 0.66f, y + h * 0.56f);
            path.lineTo (x + w, mid);
            break;
        }
        case EffectType::disperser:
        {
            path.startNewSubPath (x, mid);
            path.cubicTo (x + w * 0.32f, mid - h * 0.55f,
                          x + w * 0.68f, mid + h * 0.55f,
                          x + w, mid);
            break;
        }
        case EffectType::eq3:
        {
            path.startNewSubPath (x, y + h * 0.66f);
            path.lineTo (x + w * 0.22f, y + h * 0.66f);
            path.lineTo (x + w * 0.36f, y + h * 0.34f);
            path.lineTo (x + w * 0.58f, y + h * 0.34f);
            path.lineTo (x + w * 0.72f, y + h * 0.58f);
            path.lineTo (x + w, y + h * 0.58f);
            break;
        }
        case EffectType::comp3:
        {
            path.startNewSubPath (x, y + h * 0.80f);
            path.lineTo (x + w * 0.42f, y + h * 0.42f);
            path.cubicTo (x + w * 0.62f, y + h * 0.24f,
                          x + w * 0.80f, y + h * 0.20f,
                          x + w, y + h * 0.20f);
            break;
        }
        case EffectType::saturation:
        {
            path.startNewSubPath (x + w * 0.54f, y);
            path.lineTo (x + w * 0.22f, y + h * 0.56f);
            path.lineTo (x + w * 0.48f, y + h * 0.56f);
            path.lineTo (x + w * 0.36f, y + h);
            path.lineTo (x + w * 0.80f, y + h * 0.38f);
            path.lineTo (x + w * 0.54f, y + h * 0.38f);
            path.closeSubPath();
            g.fillPath (path);
            return;
        }
        case EffectType::none:
        default:
            path.startNewSubPath (x, mid);
            path.lineTo (x + w, mid);
            break;
    }

    g.strokePath (path, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved,
                                              juce::PathStrokeType::rounded));
}

juce::String twoPieceHeaderName (const juce::String& full)
{
    return full.fromFirstOccurrenceOf ("/", false, false).trim();
}

juce::String twoPieceHeaderEyebrow (const juce::String& full)
{
    auto eyebrow = full.upToFirstOccurrenceOf ("/", false, false).trim();
    return eyebrow.isEmpty() ? juce::String ("FX CHAIN") : eyebrow;
}
} // namespace

//==============================================================================
ShooterLookAndFeel::ShooterLookAndFeel()
{
    setColourScheme (juce::LookAndFeel_V4::getLightColourScheme());

    setColour (juce::ResizableWindow::backgroundColourId, juce::Colour (ui::canvas));
    setColour (juce::TextButton::buttonColourId, juce::Colour (ui::control));
    setColour (juce::TextButton::buttonOnColourId, juce::Colour (ui::pressed));
    setColour (juce::TextButton::textColourOffId, juce::Colour (ui::ink));
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::Label::textColourId, juce::Colour (ui::ink));
    setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (ui::trackActive));
    setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (ui::track));
    setColour (juce::Slider::thumbColourId, juce::Colour (ui::ink));
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xfff7f8fa));
    setColour (juce::ComboBox::outlineColourId, juce::Colour (ui::border));
    setColour (juce::ComboBox::textColourId, juce::Colour (ui::ink));
    setColour (juce::ComboBox::arrowColourId, juce::Colour (ui::dim));
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xfff7f7f8));
    setColour (juce::PopupMenu::textColourId, juce::Colour (0xff262a30));
    setColour (juce::PopupMenu::headerTextColourId, juce::Colour (ui::dim));
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xffdcdee4));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colour (ui::heading));
    setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff92949a));
    setColour (juce::ScrollBar::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::AlertWindow::backgroundColourId, juce::Colour (0xfff2f3f5));
    setColour (juce::AlertWindow::textColourId, juce::Colour (ui::ink));
    setColour (juce::AlertWindow::outlineColourId, juce::Colour (ui::border));
    setColour (juce::TextEditor::backgroundColourId, juce::Colours::white);
    setColour (juce::TextEditor::textColourId, juce::Colour (ui::ink));
    setColour (juce::TextEditor::outlineColourId, juce::Colour (ui::border));
    setColour (juce::TextEditor::highlightColourId, juce::Colour (0xffcfd3da));
}

juce::Font ShooterLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return bold (juce::jlimit (8.5f, 11.5f, (float) buttonHeight * 0.46f));
}

juce::Font ShooterLookAndFeel::getPopupMenuFont()
{
    return regular (12.0f);
}

void ShooterLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPos, float rotaryStartAngle,
                                           float rotaryEndAngle, juce::Slider& slider)
{
    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height)
                      .reduced (2.0f);
    const auto diameter = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto centre = bounds.getCentre();
    const auto radius = diameter * 0.5f - 1.0f;
    const auto ring = juce::jmax (2.2f, diameter * 0.085f);
    const auto angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, radius - ring * 0.5f, radius - ring * 0.5f,
                         0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (juce::Colour (ui::track).withAlpha (slider.isEnabled() ? 0.95f : 0.42f));
    g.strokePath (track, juce::PathStrokeType (ring, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));

    const auto bipolar = (bool) slider.getProperties().getWithDefault ("bipolar", false);
    const auto centreAngle = (rotaryStartAngle + rotaryEndAngle) * 0.5f;
    const auto activeStart = bipolar ? juce::jmin (centreAngle, angle) : rotaryStartAngle;
    const auto activeEnd = bipolar ? juce::jmax (centreAngle, angle) : angle;

    if (activeEnd - activeStart > 0.001f)
    {
        juce::Path active;
        active.addCentredArc (centre.x, centre.y, radius - ring * 0.5f, radius - ring * 0.5f,
                              0.0f, activeStart, activeEnd, true);
        g.setColour (juce::Colour (ui::trackActive).withAlpha (slider.isEnabled() ? 1.0f : 0.45f));
        g.strokePath (active, juce::PathStrokeType (ring, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
    }

    if (bipolar)
    {
        g.setColour (juce::Colour (0xff333333).withAlpha (slider.isEnabled() ? 0.9f : 0.4f));
        g.drawVerticalLine ((int) centre.x, bounds.getY() + 1.0f, bounds.getY() + 4.0f);
    }

    const auto capRadius = radius - ring - 1.0f;

    if (capRadius > 2.0f)
    {
        auto cap = juce::Rectangle<float> (centre.x - capRadius, centre.y - capRadius,
                                           capRadius * 2.0f, capRadius * 2.0f);
        juce::ColourGradient capGradient (juce::Colour (0xfffbfcfd), cap.getX(), cap.getY(),
                                          juce::Colour (0xffd5d7dc), cap.getRight(), cap.getBottom(),
                                          false);
        g.setGradientFill (capGradient);
        g.fillEllipse (cap);
        g.setColour (juce::Colour (0xff9a9aa0).withAlpha (0.65f));
        g.drawEllipse (cap.reduced (0.5f), 0.7f);

        const auto dirX = std::sin (angle);
        const auto dirY = -std::cos (angle);
        const auto inner = capRadius * 0.30f;
        const auto outer = capRadius * 0.82f;
        g.setColour (juce::Colour (0xff34373c).withAlpha (slider.isEnabled() ? 1.0f : 0.45f));
        g.drawLine (centre.x + dirX * inner, centre.y + dirY * inner,
                    centre.x + dirX * outer, centre.y + dirY * outer,
                    juce::jmax (1.6f, diameter * 0.035f));
    }

    if (slider.hasKeyboardFocus (true))
    {
        g.setColour (juce::Colour (ui::pressed).withAlpha (0.75f));
        g.drawEllipse (bounds.reduced (0.5f), 1.3f);
    }
}

void ShooterLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                               const juce::Colour&, bool highlighted, bool down)
{
    auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    const auto on = button.getToggleState();
    const auto flat = (bool) button.getProperties().getWithDefault ("flat", false);
    const auto radius = juce::jmin (7.0f, bounds.getHeight() * 0.34f);

    if (on || down)
    {
        g.setColour (juce::Colour (ui::pressed));
        g.fillRoundedRectangle (bounds, radius);
        g.setColour (juce::Colour (0xff38383b));
        g.drawRoundedRectangle (bounds, radius, 1.0f);
    }
    else
    {
        if (flat)
        {
            g.setColour (juce::Colour (highlighted ? 0xffffffff : ui::control));
            g.fillRoundedRectangle (bounds, radius);
        }
        else
        {
            juce::ColourGradient gradient (highlighted ? juce::Colours::white : juce::Colour (0xfffdfdfd),
                                           bounds.getX(), bounds.getY(),
                                           juce::Colour (0xffe1e4e8), bounds.getX(), bounds.getBottom(),
                                           false);
            g.setGradientFill (gradient);
            g.fillRoundedRectangle (bounds, radius);
            g.setColour (juce::Colour (ui::border));
            g.drawRoundedRectangle (bounds, radius, 1.0f);
            g.setColour (juce::Colours::white.withAlpha (0.65f));
            g.drawHorizontalLine ((int) bounds.getY() + 1, bounds.getX() + radius,
                                  bounds.getRight() - radius);
        }
    }

    if (! button.isEnabled())
    {
        g.setColour (juce::Colour (ui::panelBottom).withAlpha (0.45f));
        g.fillRoundedRectangle (bounds, radius);
    }
}

void ShooterLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button,
                                         bool, bool)
{
    const auto on = button.getToggleState();
    auto colour = button.findColour (on ? juce::TextButton::textColourOnId
                                        : juce::TextButton::textColourOffId);

    if (! button.isEnabled())
        colour = colour.withAlpha (0.45f);

    g.setColour (colour);
    g.setFont (getTextButtonFont (button, button.getHeight()));

    auto area = button.getLocalBounds().reduced (4, 0);
    g.drawFittedText (button.getButtonText(), area, juce::Justification::centred, 1, 0.82f);

    if (on && (bool) button.getProperties().getWithDefault ("underline", false))
    {
        const auto width = juce::GlyphArrangement::getStringWidthInt (getTextButtonFont (button, button.getHeight()),
                                                                      button.getButtonText());
        auto line = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), width), 10);
        g.drawHorizontalLine (line.getBottom() - 1, (float) line.getX(), (float) line.getRight());
    }
}

void ShooterLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                       int, int, int, int, juce::ComboBox& box)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    juce::ColourGradient gradient (juce::Colours::white, 0.0f, 0.0f,
                                   juce::Colour (0xffe1e4e8), 0.0f, (float) height, false);
    g.setGradientFill (gradient);
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (box.findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (bounds, 6.0f, 1.0f);

    auto arrow = juce::Rectangle<float> ((float) width - 18.0f, 0.0f, 12.0f, (float) height);
    juce::Path path;
    path.startNewSubPath (arrow.getCentreX() - 3.0f, arrow.getCentreY() - 1.5f);
    path.lineTo (arrow.getCentreX(), arrow.getCentreY() + 2.0f);
    path.lineTo (arrow.getCentreX() + 3.0f, arrow.getCentreY() - 1.5f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId));
    g.strokePath (path, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved,
                                              juce::PathStrokeType::rounded));
}

void ShooterLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (6, 1, box.getWidth() - 24, box.getHeight() - 2);
    label.setFont (regular (11.0f));
}

//==============================================================================
WaveformDisplay::WaveformDisplay()
{
    setInterceptsMouseClicks (true, false);
}

void WaveformDisplay::setEmptyMessage (juce::String message)
{
    emptyMessage = std::move (message);

    if (sample == nullptr && multiEntries.empty())
        repaint();
}

void WaveformDisplay::setContent (std::shared_ptr<const Sample> newSample,
                                  const EditSettings* newEdit, int newSelectionCount)
{
    const auto sampleChanged = sample != newSample;
    const auto hadMulti = ! multiEntries.empty();

    multiEntries.clear();
    multiScroll = 0;
    sample = std::move (newSample);
    selectedCount = newSelectionCount;
    hasEdit = newEdit != nullptr;

    if (newEdit != nullptr)
        edit = *newEdit;

    if (sample == nullptr && selectedCount <= 1)
        emptyMessage = "Select a sample to edit";

    if (sampleChanged || hadMulti)
        rebuildPeaks();

    repaint();
}

void WaveformDisplay::setMultiContent (std::vector<WaveformMultiEntry> entries,
                                       int selectionCount)
{
    sample.reset();
    hasEdit = false;
    selectedCount = selectionCount;
    multiEntries.clear();
    multiEntries.reserve (entries.size());

    for (auto& entry : entries)
        multiEntries.push_back ({ std::move (entry), {} });

    multiScroll = 0;
    rebuildMultiPeaks();
    repaint();
}

void WaveformDisplay::rebuildPeaks()
{
    peaksLeft.clear();
    peaksRight.clear();

    if (sample == nullptr || sample->buffer.getNumSamples() <= 0)
        return;

    const auto frames = sample->buffer.getNumSamples();
    const auto buckets = 1000;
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

void WaveformDisplay::rebuildMultiPeaks()
{
    for (auto& row : multiEntries)
    {
        row.peaks.clear();

        if (row.entry.sample == nullptr || row.entry.sample->buffer.getNumSamples() <= 0)
            continue;

        const auto frames = row.entry.sample->buffer.getNumSamples();
        const auto buckets = 500;
        const auto* data = row.entry.sample->buffer.getReadPointer (0);
        row.peaks.reserve ((size_t) buckets);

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

            row.peaks.emplace_back (lo, hi);
        }
    }
}

juce::Rectangle<int> WaveformDisplay::getPlotBounds() const
{
    auto area = getLocalBounds().reduced (2);

    if (area.getHeight() > 26)
        area.removeFromBottom (22);

    return area;
}

juce::Rectangle<int> WaveformDisplay::getRulerBounds() const
{
    auto area = getLocalBounds().reduced (2);
    return area.removeFromBottom (juce::jmin (18, area.getHeight()));
}

int WaveformDisplay::getVisibleTrimHandleCount() const noexcept
{
    return (multiEntries.empty() && sample != nullptr && hasEdit && selectedCount == 1) ? 2 : 0;
}

int WaveformDisplay::getRulerLabelCount() const noexcept
{
    return durationSeconds() > 0.0 ? 5 : 0;
}

double WaveformDisplay::durationSeconds() const
{
    if (! multiEntries.empty())
    {
        double longest = 0.0;

        for (const auto& row : multiEntries)
            if (row.entry.sample != nullptr)
                longest = juce::jmax (longest, row.entry.sample->lengthSeconds());

        return longest;
    }

    return sample != nullptr ? sample->lengthSeconds() : 0.0;
}

float WaveformDisplay::xForValue (double value, juce::Rectangle<float> plot) const
{
    return plot.getX() + (float) juce::jlimit (0.0, 1.0, value) * plot.getWidth();
}

double WaveformDisplay::valueForX (float x, juce::Rectangle<float> plot) const
{
    if (plot.getWidth() <= 0.0f)
        return 0.0;

    return juce::jlimit (0.0, 1.0, (double) ((x - plot.getX()) / plot.getWidth()));
}

WaveformDisplay::Handle WaveformDisplay::hitHandle (juce::Point<float> position) const
{
    if (! hasEdit || sample == nullptr || selectedCount != 1 || ! multiEntries.empty())
        return Handle::none;

    const auto plot = getPlotBounds().toFloat();
    const auto startX = xForValue (edit.start, plot);
    const auto endX = xForValue (edit.end, plot);

    const auto startDistance = std::abs (position.x - startX);
    const auto endDistance = std::abs (position.x - endX);

    if (startDistance <= 7.0f && startDistance <= endDistance)
        return Handle::start;

    if (endDistance <= 7.0f)
        return Handle::end;

    return Handle::none;
}

void WaveformDisplay::drawChannel (juce::Graphics& g,
                                   const std::vector<juce::Range<float>>& peaks,
                                   juce::Rectangle<float> area)
{
    if (peaks.empty() || area.getWidth() <= 0.0f)
        return;

    const auto mid = area.getCentreY();
    g.setColour (juce::Colour (0xff3f4046));
    g.drawHorizontalLine ((int) mid, area.getX(), area.getRight());
    g.setColour (juce::Colour (ui::coral));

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
}

void WaveformDisplay::drawRuler (juce::Graphics& g)
{
    const auto duration = durationSeconds();

    if (duration <= 0.0)
        return;

    auto ruler = getRulerBounds();
    g.setColour (juce::Colour (ui::dim));
    g.setFont (mono (8.5f));

    constexpr int labels = 5;

    for (int i = 0; i < labels; ++i)
    {
        const auto ratio = (double) i / (double) (labels - 1);
        const auto seconds = duration * ratio;
        const auto x = ruler.getX() + (int) std::round (ratio * (double) ruler.getWidth());

        juce::Rectangle<int> textArea;

        if (i == 0)
            textArea = juce::Rectangle<int> (ruler.getX(), ruler.getY(), 68, ruler.getHeight());
        else if (i == labels - 1)
            textArea = juce::Rectangle<int> (ruler.getRight() - 68, ruler.getY(), 68,
                                             ruler.getHeight());
        else
            textArea = juce::Rectangle<int> (x - 34, ruler.getY(), 68, ruler.getHeight());

        const auto justification = i == 0 ? juce::Justification::centredLeft
                                          : (i == labels - 1 ? juce::Justification::centredRight
                                                             : juce::Justification::centred);
        g.drawText (formatSeconds (seconds), textArea, justification, false);
    }
}

void WaveformDisplay::drawSingle (juce::Graphics& g, juce::Rectangle<float> plot)
{
    juce::ColourGradient background (juce::Colour (0xff1b1c21), plot.getX(), plot.getY(),
                                     juce::Colour (0xff111216), plot.getX(), plot.getBottom(),
                                     false);
    g.setGradientFill (background);
    g.fillRoundedRectangle (plot, 3.0f);

    if (sample == nullptr)
        return;

    if (sample->isStereo())
    {
        const auto gap = 3.0f;
        auto top = plot.withHeight ((plot.getHeight() - gap) * 0.5f);
        auto bottom = plot.withTrimmedTop (top.getHeight() + gap);
        drawChannel (g, peaksLeft, top.reduced (1.0f, 0.0f));
        drawChannel (g, peaksRight, bottom.reduced (1.0f, 0.0f));
    }
    else
    {
        drawChannel (g, peaksLeft, plot.reduced (1.0f, 0.0f));
    }

    if (! hasEdit)
        return;

    const auto startX = xForValue (edit.start, plot);
    const auto endX = xForValue (edit.end, plot);

    g.setColour (juce::Colours::black.withAlpha (0.5f));

    if (startX > plot.getX())
        g.fillRect (juce::Rectangle<float> (plot.getX(), plot.getY(), startX - plot.getX(),
                                            plot.getHeight()));

    if (endX < plot.getRight())
        g.fillRect (juce::Rectangle<float> (endX, plot.getY(), plot.getRight() - endX,
                                            plot.getHeight()));

    auto drawHandle = [&] (float x, const juce::String& label, bool isStart)
    {
        g.setColour (juce::Colours::white.withAlpha (0.92f));
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());

        juce::Rectangle<float> tab (isStart ? x : x - 44.0f, plot.getY() + 2.0f, 44.0f, 16.0f);
        tab = tab.constrainedWithin (plot.reduced (1.0f));
        g.setColour (juce::Colour (0xfffbfbfc));
        g.fillRoundedRectangle (tab, 3.0f);
        g.setColour (juce::Colour (ui::heading));
        g.setFont (bold (9.0f));
        g.drawText (label, tab, juce::Justification::centred, false);
    };

    drawHandle (startX, "Start", true);
    drawHandle (endX, "Stop", false);
}

void WaveformDisplay::drawMulti (juce::Graphics& g, juce::Rectangle<float> plot)
{
    g.setColour (juce::Colour (0xff202022));
    g.fillRoundedRectangle (plot, 3.0f);

    if (multiEntries.empty())
        return;

    const auto maxDuration = durationSeconds();

    if (maxDuration <= 0.0)
        return;

    constexpr int rowHeight = 38;
    constexpr int rowGap = 3;
    constexpr int pad = 3;

    const auto contentHeight = (int) multiEntries.size() * rowHeight
                               + juce::jmax (0, (int) multiEntries.size() - 1) * rowGap;
    const auto maximumScroll = juce::jmax (0, contentHeight + pad * 2 - (int) plot.getHeight());
    multiScroll = juce::jlimit (0, maximumScroll, multiScroll);

    g.saveState();
    g.reduceClipRegion (plot.toNearestInt());

    for (size_t i = 0; i < multiEntries.size(); ++i)
    {
        const auto& row = multiEntries[i];
        auto rowArea = juce::Rectangle<float> (plot.getX() + pad,
                                               plot.getY() + pad
                                                   + (float) i * (float) (rowHeight + rowGap)
                                                   - (float) multiScroll,
                                               plot.getWidth() - pad * 2.0f,
                                               (float) rowHeight);

        if (! rowArea.intersects (plot))
            continue;

        g.setColour (juce::Colour (row.entry.error.isNotEmpty() ? 0xff2b1a1a : 0xff17181c));
        g.fillRoundedRectangle (rowArea, 3.0f);

        if (row.entry.error.isNotEmpty())
        {
            g.setColour (juce::Colour (0xffd8dbe0).withAlpha (0.85f));
            g.setFont (mono (8.5f));
            g.drawFittedText (row.entry.error, rowArea.reduced (6.0f, 2.0f).toNearestInt(),
                              juce::Justification::centredLeft, 2, 0.8f);
            continue;
        }

        if (row.entry.sample == nullptr)
            continue;

        const auto& peaks = row.peaks;
        const auto mid = rowArea.getCentreY();
        g.setColour (juce::Colour (0xff3f4046));
        g.drawHorizontalLine ((int) mid, rowArea.getX() + 2.0f, rowArea.getRight() - 2.0f);

        const auto bars = juce::jmax (1, (int) rowArea.getWidth() - 4);

        if (! peaks.empty())
        {
            g.setColour (juce::Colour (ui::coral));

            for (int x = 0; x < bars; ++x)
            {
                const auto index = juce::jlimit ((size_t) 0, peaks.size() - 1,
                                                 (size_t) ((double) x / (double) bars * (double) peaks.size()));
                const auto range = peaks[index];
                const auto top = mid - range.getEnd() * rowArea.getHeight() * 0.42f;
                const auto bottom = mid - range.getStart() * rowArea.getHeight() * 0.42f;
                g.fillRect (rowArea.getX() + 2.0f + (float) x, top, 1.0f,
                            juce::jmax (1.0f, bottom - top));
            }
        }

        const auto scale = row.entry.sample->lengthSeconds() / maxDuration;
        const auto startX = rowArea.getX() + 2.0f
                            + (float) (scale * juce::jlimit (0.0, 1.0, row.entry.edit.start))
                                  * (rowArea.getWidth() - 4.0f);
        const auto stopX = rowArea.getX() + 2.0f
                           + (float) (scale * juce::jlimit (0.0, 1.0, row.entry.edit.end))
                                 * (rowArea.getWidth() - 4.0f);

        g.setColour (juce::Colour (0xff0b0b0e).withAlpha (0.66f));

        if (startX > rowArea.getX() + 2.0f)
            g.fillRect (juce::Rectangle<float> (rowArea.getX() + 2.0f, rowArea.getY(),
                                                startX - rowArea.getX() - 2.0f,
                                                rowArea.getHeight()));

        if (stopX < rowArea.getRight() - 2.0f)
            g.fillRect (juce::Rectangle<float> (stopX, rowArea.getY(),
                                                rowArea.getRight() - 2.0f - stopX,
                                                rowArea.getHeight()));

        if (row.entry.primary)
        {
            g.setColour (juce::Colour (ui::coral));
            g.fillRect (juce::Rectangle<float> (rowArea.getX(), rowArea.getY(), 2.0f,
                                                rowArea.getHeight()));
            g.setFont (bold (8.0f));
            g.drawText ("1", rowArea.withTrimmedLeft (4.0f).removeFromTop (10.0f),
                        juce::Justification::centredLeft, false);
        }
    }

    if (maximumScroll > 0)
    {
        auto trackArea = plot.removeFromRight (3.0f);
        const auto thumbHeight = juce::jmax (20.0f, trackArea.getHeight()
                                                       * (float) plot.getHeight()
                                                       / (float) (plot.getHeight() + maximumScroll));
        const auto travel = trackArea.getHeight() - thumbHeight;
        const auto offset = (float) multiScroll / (float) maximumScroll;
        g.setColour (juce::Colour (0xff777777).withAlpha (0.65f));
        g.fillRoundedRectangle (trackArea.withHeight (thumbHeight).translated (0.0f, travel * offset),
                                1.5f);
    }

    g.restoreState();
}

void WaveformDisplay::paint (juce::Graphics& g)
{
    const auto plot = getPlotBounds().toFloat();

    if (! multiEntries.empty())
    {
        drawMulti (g, plot);
    }
    else if (sample != nullptr)
    {
        drawSingle (g, plot);
    }
    else
    {
        g.setColour (juce::Colour (0xff202022));
        g.fillRoundedRectangle (plot, 3.0f);

        g.setColour (juce::Colour (0xff9aa0a8));
        g.setFont (regular (11.5f));
        const auto message = selectedCount > 1
                                 ? juce::String (selectedCount) + " SAMPLES SELECTED"
                                 : emptyMessage;
        g.drawFittedText (message, plot.reduced (12.0f).toNearestInt(),
                          juce::Justification::centred, 3, 0.85f);
    }

    drawRuler (g);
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

    const auto plot = getPlotBounds().toFloat();
    const auto value = valueForX (event.position.x, plot);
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

void WaveformDisplay::mouseWheelMove (const juce::MouseEvent&,
                                      const juce::MouseWheelDetails& wheel)
{
    if (multiEntries.empty())
        return;

    constexpr int rowHeight = 38;
    constexpr int rowGap = 3;
    constexpr int pad = 3;
    const auto contentHeight = (int) multiEntries.size() * rowHeight
                               + juce::jmax (0, (int) multiEntries.size() - 1) * rowGap;
    const auto maximumScroll = juce::jmax (0, contentHeight + pad * 2
                                                  - getPlotBounds().getHeight());
    multiScroll = juce::jlimit (0, maximumScroll,
                                multiScroll - juce::roundToInt (wheel.deltaY * 180.0f));
    repaint();
}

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
        button->setColour (juce::TextButton::textColourOffId, juce::Colour (ui::ink));
        button->getProperties().set ("flat", true);
    }

    addButton.setTooltip ("Add audio files to this playlist");
    clearButton.setTooltip ("Remove every sample from this playlist");
    addButton.onClick = [this] { chooseFiles(); };
    clearButton.onClick = [this] { owner.promptClearPlaylist (index); };

    auto configureMixLabel = [this] (juce::Label& label, const juce::String& text)
    {
        addAndMakeVisible (label);
        label.setText (text, juce::dontSendNotification);
        label.setFont (medium (10.0f));
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, juce::Colour (ui::ink));
        label.setInterceptsMouseClicks (false, false);
    };

    configureMixLabel (volumeLabel, "Volume");
    configureMixLabel (panLabel, "Pan");

    auto configureValue = [this] (juce::Label& label, const juce::String& text)
    {
        addAndMakeVisible (label);
        label.setText (text, juce::dontSendNotification);
        label.setFont (mono (8.5f));
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, juce::Colour (ui::dim));
        label.setInterceptsMouseClicks (false, false);
    };

    configureValue (volumeValue, "0 dB");
    configureValue (panValue, "C");

    auto configureSlider = [this] (juce::Slider& slider)
    {
        addAndMakeVisible (slider);
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setRotaryParameters (juce::degreesToRadians (225.0f),
                                    juce::degreesToRadians (495.0f), true);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setWantsKeyboardFocus (false);
        slider.setMouseDragSensitivity (150);
    };

    configureSlider (volumeSlider);
    volumeSlider.setRange (-60.0, 12.0, 0.1);
    volumeSlider.setDoubleClickReturnValue (true, 0.0);
    volumeSlider.setTooltip ("Lane volume. 0 dB is unity and the default.");
    volumeSlider.onValueChange = [this]
    {
        if (updatingMix)
            return;

        volumeValue.setText (formatDbShort ((float) volumeSlider.getValue()),
                             juce::dontSendNotification);
        commitVolume ((float) volumeSlider.getValue());
    };

    configureSlider (panSlider);
    panSlider.setRange (-1.0, 1.0, 0.01);
    panSlider.setDoubleClickReturnValue (true, 0.0);
    panSlider.setTooltip ("Lane balance. Centre (C) is unity and the default.");
    panSlider.getProperties().set ("bipolar", true);
    panSlider.onValueChange = [this]
    {
        if (updatingMix)
            return;

        panValue.setText (formatPan ((float) panSlider.getValue()), juce::dontSendNotification);
        commitPan ((float) panSlider.getValue());
    };

    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (true);
    refreshMixWidgets();
}

juce::Rectangle<int> PlaylistLane::getHeaderBounds() const
{
    return getLocalBounds().withHeight (headerHeight);
}

juce::Rectangle<int> PlaylistLane::getMixBounds() const
{
    return getLocalBounds().removeFromBottom (mixHeight);
}

juce::Rectangle<int> PlaylistLane::getRowsBounds() const
{
    auto bounds = getLocalBounds();
    bounds.removeFromTop (headerHeight);
    bounds.removeFromBottom (footerHeight + mixHeight);
    return bounds.reduced (8, 0);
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

juce::String PlaylistLane::getRowLeadingGlyph (int row) const
{
    if (! juce::isPositiveAndBelow (row, store.getNumFiles (index)))
        return {};

    return owner.isEntrySelected ({ index, row }) ? ">" : "wave";
}

void PlaylistLane::paint (juce::Graphics& g)
{
    const bool active = owner.getActivePlaylist() == index;
    auto window = getLocalBounds().withTrimmedBottom (mixHeight).toFloat();

    g.setColour (juce::Colour (ui::window));
    g.fillRoundedRectangle (window, 14.0f);
    g.setColour (juce::Colour (active ? ui::heading : ui::windowEdge));
    g.drawRoundedRectangle (window.reduced (0.5f), 14.0f, active ? 2.0f : 1.0f);

    auto header = getHeaderBounds().reduced (8, 0);

    if (active)
    {
        g.setColour (juce::Colour (ui::heading));
        g.setFont (regular (8.0f));
        g.drawText (juce::String::fromUTF8 ("\xe2\x97\x86"),
                    header.removeFromLeft (10).withTrimmedTop (9).withHeight (10),
                    juce::Justification::centredLeft, false);
        header.removeFromLeft (2);
    }

    const auto badgeText = getFxOwnershipBadge();

    if (badgeText.isNotEmpty())
    {
        auto badge = juce::Rectangle<int> (getWidth() - 30, 8, 22, 12);
        g.setColour (juce::Colour (ui::pressed));
        g.fillRoundedRectangle (badge.toFloat(), 2.5f);
        g.setColour (juce::Colours::white);
        g.setFont (bold (7.0f));
        g.drawText (badgeText, badge, juce::Justification::centred, false);
    }

    auto titleArea = getLocalBounds().withTrimmedTop (4).withHeight (20).reduced (20, 0);
    g.setColour (juce::Colour (ui::heading));
    g.setFont (black (17.0f).withHorizontalScale (1.05f));
    g.drawFittedText (store.getPlaylistName (index), titleArea,
                      juce::Justification::centred, 1, 0.72f);

    auto modeArea = juce::Rectangle<int> (0, 24, getWidth(), 11);
    const juce::String prefix ("mode : ");
    // The 0.3.6 native fallback has no Random control; say so instead of
    // displaying a selectable-looking mode that would imply both modes work.
    const juce::String value ("Sequence (fixed)");
    const auto prefixWidth = juce::GlyphArrangement::getStringWidthInt (regular (9.0f), prefix);
    const auto valueWidth = juce::GlyphArrangement::getStringWidthInt (medium (9.0f), value);
    const auto total = prefixWidth + valueWidth;
    const auto startX = (getWidth() - total) / 2;
    g.setFont (regular (9.0f));
    g.setColour (juce::Colour (ui::faint));
    g.drawText (prefix, startX, modeArea.getY(), prefixWidth, modeArea.getHeight(),
                juce::Justification::centredLeft, false);
    g.setFont (medium (9.0f));
    g.setColour (juce::Colour (ui::ink));
    g.drawText (value, startX + prefixWidth, modeArea.getY(), valueWidth, modeArea.getHeight(),
                juce::Justification::centredLeft, false);

    g.setColour (juce::Colour (ui::windowLine));
    g.fillRect (0, headerHeight - 2, getWidth(), 2);

    auto rows = getRowsBounds();
    const auto count = store.getNumFiles (index);

    g.saveState();
    g.reduceClipRegion (rows);

    if (count == 0)
    {
        auto empty = rows.withSizeKeepingCentre (rows.getWidth(), 34);
        g.setColour (juce::Colour (0xff3b3d43));
        g.setFont (medium (10.5f));
        g.drawText ("Empty playlist", empty.removeFromTop (16),
                    juce::Justification::centred, false);
        g.setColour (juce::Colour (ui::faint));
        g.setFont (regular (9.5f));
        g.drawText ("Drop samples here", empty, juce::Justification::centred, false);
    }
    else
    {
        const auto visibleRows = rows.getHeight() / rowHeight;

        for (int r = 0; r < juce::jmax (visibleRows + 1, juce::jmin (count, 8)); ++r)
        {
            auto rowBounds = juce::Rectangle<int> (rows.getX(), rows.getY() + r * rowHeight - scrollOffset,
                                                   rows.getWidth(), rowHeight);

            if (! rowBounds.intersects (rows))
                continue;

            if (r >= count)
                continue;

            const auto* entry = store.getEntry (index, r);

            if (entry == nullptr)
                continue;

            const bool isSelected = owner.isEntrySelected ({ index, r });
            const auto glyph = getRowLeadingGlyph (r);

            if (isSelected)
            {
                g.setColour (juce::Colour (0xffe1e2e5));
                g.fillRoundedRectangle (rowBounds.toFloat().reduced (0.5f), 4.0f);
                g.setColour (juce::Colour (ui::borderStrong));
                g.drawRoundedRectangle (rowBounds.toFloat().reduced (0.5f), 4.0f, 1.0f);
                g.setColour (juce::Colour (0xff35363a));
                g.fillRect (rowBounds.getX() + 1, rowBounds.getY() + 3, 2,
                            rowBounds.getHeight() - 6);

                g.setColour (juce::Colour (ui::heading));
                g.setFont (bold (11.0f));
                g.drawText (juce::String::fromUTF8 ("\xe2\x80\xba"),
                            rowBounds.removeFromLeft (14).reduced (3, 0),
                            juce::Justification::centred, false);
            }
            else
            {
                drawWaveGlyph (g, rowBounds.removeFromLeft (14).reduced (2, 5).toFloat(),
                               juce::Colour (0xff5d5750));
            }

            juce::String label;

            if (entry->missing)
                label << "[missing] ";

            label << entry->displayName;

            g.setColour (entry->missing ? juce::Colour (ui::alert)
                                        : (isSelected ? juce::Colour (ui::heading)
                                                      : juce::Colour (0xff5d5750)));
            g.setFont (regular (isSelected ? 11.0f : 10.5f));
            g.drawText (label, rowBounds.reduced (2, 0), juce::Justification::centredLeft, true);

            juce::ignoreUnused (glyph);
        }
    }

    g.restoreState();

    if (maxScroll() > 0)
    {
        auto track = rows.toFloat().removeFromRight (3.0f);
        const auto visible = (float) rows.getHeight() / (float) (rows.getHeight() + maxScroll());
        const auto thumbHeight = juce::jmax (18.0f, track.getHeight() * visible);
        const auto travel = track.getHeight() - thumbHeight;
        const auto offset = (float) scrollOffset / (float) maxScroll();
        g.setColour (juce::Colour (0xffb9aea3));
        g.fillRoundedRectangle (track.withHeight (thumbHeight).translated (0.0f, travel * offset), 1.5f);
    }

    if (dragOver)
    {
        g.setColour (juce::Colour (ui::heading));
        juce::Path border;
        border.addRoundedRectangle (window.reduced (1.5f), 14.0f);
        juce::Path dashed;
        const float lengths[] = { 6.0f, 4.0f };
        juce::PathStrokeType (2.0f).createDashedStroke (dashed, border, lengths, 2);
        g.strokePath (dashed, juce::PathStrokeType (2.0f));
    }
}

void PlaylistLane::resized()
{
    auto window = getLocalBounds().withTrimmedBottom (mixHeight);
    auto footer = window.removeFromBottom (footerHeight).reduced (8, 3);
    const auto half = footer.getWidth() / 2;
    clearButton.setBounds (footer.removeFromLeft (half).reduced (2, 0));
    addButton.setBounds (footer.reduced (2, 0));

    auto mix = getMixBounds();

    auto layoutMixCell = [this] (juce::Rectangle<int> cell, juce::Label& label,
                                 juce::Slider& slider, juce::Label& value, int knobSize)
    {
        value.setBounds (cell.removeFromBottom (10));
        label.setBounds (cell.removeFromBottom (11));
        const auto knob = juce::jmin (cell.getHeight(), knobSize, cell.getWidth());
        slider.setBounds (cell.withSizeKeepingCentre (knob, knob));
    };

    auto left = mix.removeFromLeft (mix.getWidth() / 2).reduced (6, 0);
    auto right = mix.reduced (6, 0);
    layoutMixCell (left, panLabel, panSlider, panValue, 26);
    layoutMixCell (right, volumeLabel, volumeSlider, volumeValue, 32);
}

void PlaylistLane::mouseDown (const juce::MouseEvent& event)
{
    owner.setActivePlaylist (index);
    grabKeyboardFocus();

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

bool PlaylistLane::keyPressed (const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();

    if (code != juce::KeyPress::backspaceKey && code != juce::KeyPress::deleteKey)
        return false;

    if (key.getModifiers().isAnyModifierKeyDown())
        return false;

    if (auto* focused = juce::Component::getCurrentlyFocusedComponent())
        if (focused != this)
            return false;

    owner.removeSelectedSample (index);
    return true;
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
    volumeValue.setText (formatDbShort (volume), juce::dontSendNotification);
    panValue.setText (formatPan (pan), juce::dontSendNotification);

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

    if (unit == "stages")
        return juce::String (juce::roundToInt (value)) + " st";

    if (unit == "Q")
        return juce::String (value, 2) + " Q";

    return juce::String (value, 1);
}
} // namespace

int FxDeviceCard::getWidthForType (EffectType type)
{
    return getWidthForModel (type, 0);
}

int FxDeviceCard::getWidthForModel (EffectType type, int modelVersion)
{
    const auto numParams = juce::jmax (1, getEffectDescriptorForModel (type, modelVersion).numParams);
    return numParams >= 5 ? wideWidth : minWidth;
}

FxDeviceCard::FxDeviceCard (int playlistIndex, int slotIdToUse,
                            ShooterAudioProcessorEditor& ownerEditor)
    : owner (ownerEditor), store (ownerEditor.getStore()),
      playlist (playlistIndex), slotId (slotIdToUse)
{
    const auto* slot = store.getFxSlotById (playlist, slotId);
    type = slot != nullptr ? slot->type : EffectType::none;
    modelVersion = slot != nullptr ? slot->modelVersion : 0;

    bypassButton.setTooltip ("Bypass or enable this effect");
    bypassButton.getProperties().set ("flat", true);
    bypassButton.onClick = [this]
    {
        const auto* current = store.getFxSlotById (playlist, slotId);

        if (current != nullptr)
            store.setFxBypass (playlist, slotId, ! current->bypassed);
    };
    addAndMakeVisible (bypassButton);

    earlierButton.setTooltip ("Move this effect earlier in the chain");
    earlierButton.getProperties().set ("flat", true);
    earlierButton.onClick = [this] { store.moveFxSlot (playlist, slotId, -1); };
    addAndMakeVisible (earlierButton);

    laterButton.setTooltip ("Move this effect later in the chain");
    laterButton.getProperties().set ("flat", true);
    laterButton.onClick = [this] { store.moveFxSlot (playlist, slotId, 1); };
    addAndMakeVisible (laterButton);

    removeButton.setTooltip ("Remove this effect from the chain");
    removeButton.getProperties().set ("flat", true);
    removeButton.setColour (juce::TextButton::textColourOffId, juce::Colour (ui::alert));
    removeButton.onClick = [this] { store.removeFxSlot (playlist, slotId); };
    addAndMakeVisible (removeButton);

    const auto& descriptor = getEffectDescriptorForModel (type, modelVersion);

    for (int i = 0; i < descriptor.numParams; ++i)
    {
        const auto& info = descriptor.params[(size_t) i];
        auto widget = std::make_unique<ParamWidgets>();
        widget->paramIndex = i;

        widget->title.setText (info.label, juce::dontSendNotification);
        widget->title.setFont (bold (8.0f));
        widget->title.setJustificationType (juce::Justification::centred);
        widget->title.setColour (juce::Label::textColourId, juce::Colour (ui::dim));
        widget->title.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (widget->title);

        widget->value.setFont (mono (8.0f));
        widget->value.setJustificationType (juce::Justification::centred);
        widget->value.setColour (juce::Label::textColourId, juce::Colour (ui::ink));
        widget->value.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (widget->value);

        auto& slider = widget->slider;
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setRotaryParameters (juce::degreesToRadians (225.0f),
                                    juce::degreesToRadians (495.0f), true);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRange ((double) info.minValue, (double) info.maxValue, 0.0);
        slider.setDoubleClickReturnValue (true, (double) info.defaultValue);
        slider.setMouseDragSensitivity (140);

        if (info.minValue < 0.0f && info.maxValue > 0.0f)
            slider.getProperties().set ("bipolar", true);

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

    store.setFxParam (playlist, slotId, index, (float) value);
}

void FxDeviceCard::refresh()
{
    const auto* slot = store.getFxSlotById (playlist, slotId);

    if (slot == nullptr)
        return;

    bypassed = slot->bypassed;
    bypassButton.setButtonText (bypassed ? "BYP" : "ON");
    bypassButton.setColour (juce::TextButton::textColourOffId,
                            juce::Colour (bypassed ? ui::dim : ui::ink));

    const auto order = store.getFxSlotOrder (playlist, slotId);
    const auto count = store.getNumFxSlots (playlist);
    earlierButton.setEnabled (order > 0);
    laterButton.setEnabled (order >= 0 && order + 1 < count);

    updating = true;

    const auto& descriptor = getEffectDescriptorForModel (type, modelVersion);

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

juce::Rectangle<int> FxDeviceCard::getPlateBounds() const
{
    auto area = getLocalBounds().reduced (10, 4);
    area.removeFromTop (headerHeight);
    const auto plateHeight = juce::jlimit (44, 92, getHeight() - headerHeight - 10 - 116);
    return area.removeFromTop (juce::jmin (plateHeight, area.getHeight()));
}

juce::Rectangle<int> FxDeviceCard::getParamBounds (int index) const
{
    if (! juce::isPositiveAndBelow (index, (int) params.size()))
        return {};

    auto body = getLocalBounds().reduced (8, 3);
    body.removeFromTop (headerHeight);
    body.removeFromTop (getPlateBounds().getHeight());
    body.removeFromBottom (2);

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
    auto header = getHeaderBounds().reduced (6, 3);

    bypassButton.setBounds (header.removeFromLeft (46));
    header.removeFromLeft (4);
    removeButton.setBounds (header.removeFromRight (22));
    header.removeFromRight (4);
    laterButton.setBounds (header.removeFromRight (22));
    header.removeFromRight (2);
    earlierButton.setBounds (header.removeFromRight (22));

    for (size_t i = 0; i < params.size(); ++i)
    {
        auto cell = getParamBounds ((int) i);

        if (cell.isEmpty())
            continue;

        auto& widget = *params[i];
        widget.title.setBounds (cell.removeFromTop (11));
        widget.value.setBounds (cell.removeFromBottom (11));

        const auto knob = juce::jmin (cell.getWidth() - 4, cell.getHeight() - 2, 42);
        widget.slider.setBounds (cell.withSizeKeepingCentre (juce::jmax (18, knob),
                                                             juce::jmax (18, knob)));
    }
}

void FxDeviceCard::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const auto selected = owner.isRackSlotSelected (playlist, slotId);
    const auto hover = isMouseOver (true);

    juce::Path cardShape;
    cardShape.addRoundedRectangle (bounds, 12.0f);

    juce::ColourGradient cardGradient (juce::Colour (0xfffdfdfd), bounds.getX(), bounds.getY(),
                                       juce::Colour (0xffededee), bounds.getX(), bounds.getBottom(),
                                       false);
    g.setGradientFill (cardGradient);
    g.fillPath (cardShape);

    g.setColour (juce::Colour (selected ? ui::heading
                                        : (hover ? 0xff7a7d84 : 0xffc7c9ce)));
    g.drawRoundedRectangle (bounds.reduced (0.75f), 12.0f, selected ? 2.0f : 1.0f);

    if (selected)
    {
        g.setColour (juce::Colour (ui::heading));
        g.fillRect (juce::Rectangle<float> (bounds.getX() + 1.0f, bounds.getY() + 10.0f,
                                            2.0f, bounds.getHeight() - 20.0f));
    }

    auto plate = getPlateBounds().toFloat();
    juce::ColourGradient plateGradient (juce::Colour (bypassed ? 0xff202226 : ui::plateTop),
                                        plate.getX(), plate.getY(),
                                        juce::Colour (bypassed ? 0xff101114 : ui::plateBottom),
                                        plate.getX(), plate.getBottom(), false);
    g.setGradientFill (plateGradient);
    g.fillRoundedRectangle (plate, 9.0f);
    g.setColour (juce::Colours::white.withAlpha (0.16f));
    g.drawHorizontalLine ((int) plate.getY() + 1, plate.getX() + 9.0f, plate.getRight() - 9.0f);

    const auto& descriptor = getEffectDescriptorForModel (type, modelVersion);
    juce::String name = descriptor.name;

    if (type == EffectType::disperser && modelVersion == 0)
        name += " Legacy";

    if (selected)
        name = "> " + name;

    auto iconArea = plate.reduced (18.0f, 6.0f).withTrimmedBottom (18.0f);
    drawEffectIcon (g, type, iconArea, juce::Colours::white.withAlpha (bypassed ? 0.5f : 0.92f));

    auto nameArea = plate.removeFromBottom (18.0f).toNearestInt();
    g.setColour (juce::Colours::white.withAlpha (bypassed ? 0.55f : 1.0f));
    g.setFont (bold (11.0f));
    g.drawFittedText (name, nameArea, juce::Justification::centred, 1, 0.75f);

    if (bypassed)
    {
        const auto width = juce::GlyphArrangement::getStringWidthInt (bold (11.0f), name);
        auto line = nameArea.withSizeKeepingCentre (juce::jmin (nameArea.getWidth(), width), 10);
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        g.drawHorizontalLine (line.getCentreY(), (float) line.getX(), (float) line.getRight());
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
              EffectType::comp3, EffectType::saturation, EffectType::noir };

    for (size_t i = 0; i < buttons.size(); ++i)
    {
        auto& button = buttons[i];
        button.setButtonText (getEffectDescriptor (types[i]).name);
        button.setTooltip (juce::String ("Append ") + getEffectDescriptor (types[i]).name
                               + " to the active lane chain");
        button.getProperties().set ("flat", true);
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

    g.setColour (juce::Colour (0xffececef));
    g.fillRoundedRectangle (bounds, 12.0f);

    juce::Path outline;
    outline.addRoundedRectangle (bounds.reduced (1.0f), 12.0f);
    juce::Path dashed;
    const float lengths[] = { 5.0f, 4.0f };
    juce::PathStrokeType (1.2f).createDashedStroke (dashed, outline, lengths, 2);
    g.setColour (juce::Colour (0xff84868d));
    g.strokePath (dashed, juce::PathStrokeType (1.2f));

    auto header = getHeaderBounds().reduced (8, 0);
    g.setColour (juce::Colour (chainFull ? ui::dim : ui::heading));
    g.setFont (bold (9.0f));
    g.drawText (chainFull ? "CHAIN FULL" : "ADD FX", header, juce::Justification::centred, false);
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
    titleLabel.setText ("FX CHAIN", juce::dontSendNotification);
    titleLabel.setVisible (false);

    addAndMakeVisible (countLabel);
    countLabel.setFont (mono (8.5f));
    countLabel.setJustificationType (juce::Justification::centredRight);
    countLabel.setColour (juce::Label::textColourId, juce::Colour (ui::dim));
    countLabel.setInterceptsMouseClicks (false, false);

    cardsViewport.setScrollBarsShown (false, true, false, true);
    cardsViewport.setScrollBarThickness (8);
    cardsViewport.setViewedComponent (&cardsContent, false);
    cardsViewport.setOpaque (false);
    cardsViewport.getHorizontalScrollBar().setColour (juce::ScrollBar::backgroundColourId,
                                                      juce::Colours::transparentBlack);
    cardsViewport.getHorizontalScrollBar().setColour (juce::ScrollBar::thumbColourId,
                                                      juce::Colour (0xff92949a));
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
        titleLabel.setText ("FX CHAIN / " + store.getPlaylistName (activePlaylist).toUpperCase(),
                            juce::dontSendNotification);
        countLabel.setText (juce::String (store.getNumFxSlots (activePlaylist))
                                + "/" + juce::String (maxFxSlots)
                                + " INSERTS  \xc2\xb7  SIGNAL LEFT TO RIGHT",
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
    for (int i = (int) cards.size(); --i >= 0;)
    {
        auto& card = *cards[(size_t) i];
        auto drop = card.getPlaylistIndex() != activePlaylist;

        if (! drop)
        {
            const auto* slot = store.getFxSlotById (activePlaylist, card.getSlotId());
            drop = slot == nullptr || slot->type != card.getType()
                   || slot->modelVersion != card.getModelVersion();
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
        card->setSize (FxDeviceCard::getWidthForModel (slot->type, slot->modelVersion), 160);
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
    constexpr int gap = 3;
    constexpr int edge = 0;
    int total = edge;

    for (const auto& card : cards)
        total += FxDeviceCard::getWidthForModel (card->getType(), card->getModelVersion()) + gap;

    total += FxAddCard::preferredWidth + edge;

    const auto viewWidth = cardsViewport.getWidth();
    const auto needsScroll = total > viewWidth;
    const auto contentHeight = juce::jmax (160, cardsViewport.getHeight() - (needsScroll ? 8 : 0));

    cardsContent.setSize (juce::jmax (total, viewWidth), contentHeight);

    int x = edge;

    for (auto& card : cards)
    {
        const auto width = FxDeviceCard::getWidthForModel (card->getType(), card->getModelVersion());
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
    auto area = getLocalBounds().reduced (16, 8);

    auto header = area.removeFromTop (22);
    countLabel.setBounds (header.removeFromRight (juce::jlimit (180, 300, header.getWidth() / 2)));
    area.removeFromTop (6);
    area.removeFromBottom (12);

    cardsViewport.setBounds (area);
    layoutCards();
}

void FxChainStrip::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    fillPanel (g, bounds, 20.0f);

    auto header = getLocalBounds().reduced (16, 8).removeFromTop (22);
    const auto eyebrow = twoPieceHeaderEyebrow (titleLabel.getText());
    const auto name = twoPieceHeaderName (titleLabel.getText());
    const auto eyebrowWidth = juce::GlyphArrangement::getStringWidthInt (mono (8.0f), eyebrow);

    g.setFont (mono (8.0f, true));
    g.setColour (juce::Colour (ui::dim));
    g.drawText (eyebrow, header.removeFromLeft (eyebrowWidth),
                juce::Justification::centredLeft, false);
    header.removeFromLeft (10);
    g.setFont (black (16.0f));
    g.setColour (juce::Colour (ui::heading));
    g.drawText (name, header, juce::Justification::centredLeft, true);

    auto tray = cardsViewport.getBounds().expanded (5).toFloat();
    g.setColour (juce::Colour (0xffcccbcd));
    g.fillRoundedRectangle (tray, 14.0f);
    g.setColour (juce::Colour (0x37000000));
    g.drawRoundedRectangle (tray.reduced (0.5f), 14.0f, 1.0f);

    auto footnote = getLocalBounds().reduced (16, 8).removeFromBottom (10);
    g.setFont (regular (8.5f));
    g.setColour (juce::Colour (ui::dim));
    g.drawText ("Inserts process left to right. Double-click a knob to reset.",
                footnote, juce::Justification::centredLeft, false);

    if (cards.empty() && ! cardsViewport.getBounds().isEmpty())
    {
        auto hint = cardsViewport.getBounds().withTrimmedLeft (FxAddCard::preferredWidth + 14);
        if (hint.getWidth() > 180)
        {
            g.setColour (juce::Colour (ui::dim));
            g.setFont (bold (9.0f));
            g.drawText ("EMPTY CHAIN - PICK A TYPE IN + ADD FX",
                        hint.withSizeKeepingCentre (hint.getWidth(), 20),
                        juce::Justification::centredLeft, false);
        }
    }
}

//==============================================================================
PresetBar::PresetBar()
{
    addAndMakeVisible (presetsButton);
    addAndMakeVisible (presetLabel);
    addAndMakeVisible (status);

    presetsButton.setTooltip ("Saved kits from the internal preset library");
    presetsButton.onClick = [this] { showMenu(); };

    presetLabel.setText ("Preset: none", juce::dontSendNotification);
    presetLabel.setFont (mono (9.0f, true));
    presetLabel.setColour (juce::Label::textColourId, juce::Colour (ui::ink));
    presetLabel.setJustificationType (juce::Justification::centredLeft);

    status.setFont (regular (9.0f));
    status.setColour (juce::Label::textColourId, juce::Colour (ui::dim));
    status.setJustificationType (juce::Justification::centredLeft);
}

void PresetBar::setPresets (const juce::Array<PresetInfo>& presets, const juce::String& currentName)
{
    entries = presets;
    const auto shown = currentName.isEmpty() || currentName == "No preset"
                           ? juce::String ("none") : currentName;
    presetLabel.setText ("Preset: " + shown, juce::dontSendNotification);
}

void PresetBar::setStatus (const juce::String& message, bool isError)
{
    statusIsError = isError;
    status.setText (message, juce::dontSendNotification);
    status.setColour (juce::Label::textColourId,
                      juce::Colour (isError ? ui::alert : ui::dim));
}

void PresetBar::showMenu()
{
    juce::PopupMenu menu;

    for (int i = 0; i < entries.size(); ++i)
        menu.addItem (i + 1, entries.getReference (i).collection + " / "
                                  + entries.getReference (i).name);

    if (entries.isEmpty())
        menu.addItem (2000, "No saved presets", false, false);

    menu.addSeparator();
    menu.addItem (1000, "Save As...");
    menu.addItem (1001, "Refresh library");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetsButton),
                        [safe = juce::Component::SafePointer<PresetBar> (this)] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            if (result >= 1 && result <= safe->entries.size())
                            {
                                if (safe->onLoad != nullptr)
                                    safe->onLoad (safe->entries.getReference (result - 1).file);
                            }
                            else if (result == 1000)
                            {
                                if (safe->onSaveAs != nullptr)
                                    safe->onSaveAs();
                            }
                            else if (result == 1001)
                            {
                                if (safe->onRefresh != nullptr)
                                    safe->onRefresh();
                            }
                        });
}

void PresetBar::paint (juce::Graphics&)
{
}

void PresetBar::resized()
{
    auto area = getLocalBounds();
    presetsButton.setBounds (area.removeFromLeft (86).reduced (0, 1));
    area.removeFromLeft (7);
    presetLabel.setBounds (area.removeFromLeft (juce::jmin (190, area.getWidth() / 2)));
    area.removeFromLeft (6);
    status.setBounds (area);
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
    constexpr int gap = 10;
    return 12 + (int) lanes.size() * (PlaylistLane::preferredWidth + gap) + 120 + 12;
}

void LaneStrip::resized()
{
    constexpr int gap = 10;
    int x = 12;

    for (auto& lane : lanes)
    {
        lane->setBounds (x, 4, PlaylistLane::preferredWidth,
                         juce::jmax (160, laneHeight - 8));
        x += PlaylistLane::preferredWidth + gap;
    }

    addTile.setBounds (x, 4, 120, juce::jmax (160, laneHeight - 8));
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

    g.setColour (juce::Colour (hover ? 0xfffbfcfd : 0xffe4e5e8));
    g.fillRoundedRectangle (bounds, 16.0f);

    juce::Path outline;
    outline.addRoundedRectangle (bounds.reduced (1.0f), 16.0f);
    juce::Path dashed;
    const float lengths[] = { 6.0f, 4.0f };
    juce::PathStrokeType (1.4f).createDashedStroke (dashed, outline, lengths, 2);
    g.setColour (juce::Colour (0xff84868d));
    g.strokePath (dashed, juce::PathStrokeType (1.4f));

    g.setColour (juce::Colour (ui::heading));
    g.setFont (regular (38.0f));
    g.drawText ("+", bounds.withTrimmedTop (10.0f).withHeight (52.0f),
                juce::Justification::centred, false);
    g.setFont (bold (10.0f));
    g.drawText ("CUSTOM", bounds.withTrimmedTop (70.0f).removeFromTop (18.0f),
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
    addAndMakeVisible (hintLabel);

    selectionLabel.setFont (bold (12.0f));
    selectionLabel.setJustificationType (juce::Justification::centredRight);
    selectionLabel.setColour (juce::Label::textColourId, juce::Colour (ui::heading));

    hintLabel.setFont (regular (8.0f));
    hintLabel.setJustificationType (juce::Justification::centredLeft);
    hintLabel.setColour (juce::Label::textColourId, juce::Colour (ui::faint));
    hintLabel.setInterceptsMouseClicks (false, false);
    hintLabel.setText ("Drag Start / Stop. Backspace / Delete removes this entry, never the file.",
                       juce::dontSendNotification);

    fields = { &tune, &reverse, &pan, &level, &swap };

    auto configureLabel = [] (juce::Label& label, float height, bool useMono = false)
    {
        label.setFont (useMono ? mono (height) : bold (height));
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, juce::Colour (ui::dim));
        label.setInterceptsMouseClicks (false, false);
    };

    auto configureSlider = [this, &configureLabel] (FieldWidgets& field, const juce::String& title,
                                                    double minimum, double maximum, double interval,
                                                    EditField editField, bool bipolar)
    {
        field.isToggle = false;
        addAndMakeVisible (field.title);
        configureLabel (field.title, 8.0f);
        field.title.setText (title, juce::dontSendNotification);

        addAndMakeVisible (field.slider);
        field.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        field.slider.setRotaryParameters (juce::degreesToRadians (225.0f),
                                          juce::degreesToRadians (495.0f), true);
        field.slider.setRange (minimum, maximum, interval);
        field.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        field.slider.setMouseDragSensitivity (150);

        if (bipolar)
            field.slider.getProperties().set ("bipolar", true);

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

            switch (editField)
            {
                case EditField::Tune:
                    field.value.setText (formatTune ((float) field.slider.getValue()),
                                         juce::dontSendNotification);
                    break;
                case EditField::Pan:
                    field.value.setText (formatPan ((float) field.slider.getValue()),
                                         juce::dontSendNotification);
                    break;
                case EditField::Level:
                    field.value.setText (formatDbShort ((float) field.slider.getValue()),
                                         juce::dontSendNotification);
                    break;
                default:
                    break;
            }

            if (! sliderDragging)
                queueEdit (editField, field.slider.getValue());
        };

        addAndMakeVisible (field.value);
        configureLabel (field.value, 8.0f, true);
        field.value.setColour (juce::Label::textColourId, juce::Colour (ui::ink));
    };

    configureSlider (tune, "TUNE", -24.0, 24.0, 1.0, EditField::Tune, true);
    configureSlider (pan, "PAN", -1.0, 1.0, 0.01, EditField::Pan, true);
    configureSlider (level, "LEVEL", -60.0, 12.0, 0.1, EditField::Level, false);
    tune.slider.setDoubleClickReturnValue (true, 0.0);
    pan.slider.setDoubleClickReturnValue (true, 0.0);
    level.slider.setDoubleClickReturnValue (true, 0.0);
    tune.slider.setTooltip ("Semitone offset. Double-click to reset.");
    pan.slider.setTooltip ("Entry balance. Centre is unity.");
    level.slider.setTooltip ("Entry level. 0 dB is unity.");

    auto configureToggle = [this, &configureLabel] (FieldWidgets& field, const juce::String& title,
                                                    const juce::String& buttonText, EditField editField)
    {
        field.isToggle = true;
        addAndMakeVisible (field.title);
        configureLabel (field.title, 8.0f);
        field.title.setText (title, juce::dontSendNotification);

        addAndMakeVisible (field.toggle);
        field.toggle.setButtonText (buttonText);
        field.toggle.setClickingTogglesState (true);
        field.toggle.getProperties().set ("underline", true);
        field.toggle.onClick = [this, &field, editField]
        {
            commitToggle (editField, field.toggle.getToggleState() ? 1.0 : 0.0);
        };

        addAndMakeVisible (field.value);
        configureLabel (field.value, 8.0f, true);
        field.value.setColour (juce::Label::textColourId, juce::Colour (ui::ink));
    };

    configureToggle (reverse, "REVERSE", "REVERSE", EditField::Reverse);
    configureToggle (swap, "CHANNELS", "L/R", EditField::Swap);

    addAndMakeVisible (transientTool.title);
    configureLabel (transientTool.title, 8.0f);
    transientTool.title.setText ("NEXT TRANSIENT", juce::dontSendNotification);
    transientTool.title.setJustificationType (juce::Justification::centredLeft);
    transientTool.title.setMinimumHorizontalScale (0.8f);

    addAndMakeVisible (transientTool.button);
    transientTool.button.setTooltip ("Moves START to the next detected transient before END, "
                                     "using the SENSITIVITY setting. Never wraps; END and the "
                                     "other settings are not changed.");
    transientTool.button.onClick = [this] { nextTransientClicked(); };

    addAndMakeVisible (transientTool.sensitivity);
    transientTool.sensitivity.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    transientTool.sensitivity.setRotaryParameters (juce::degreesToRadians (225.0f),
                                                    juce::degreesToRadians (495.0f), true);
    transientTool.sensitivity.setRange (0.0, 1.0, 0.01);
    transientTool.sensitivity.setValue (defaultTransientSensitivity, juce::dontSendNotification);
    transientTool.sensitivity.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    transientTool.sensitivity.setDoubleClickReturnValue (true, defaultTransientSensitivity);
    transientTool.sensitivity.setName ("Transient sensitivity");
    transientTool.sensitivity.setMouseDragSensitivity (150);
    transientTool.sensitivity.setTooltip ("Transient sensitivity: higher values detect weaker "
                                           "attacks. 50% matches the 0.3.3 detector. Moving the "
                                           "knob never moves START or changes playback; click "
                                           "NEXT to move START.");
    transientTool.sensitivity.onValueChange = [this] { updateTransientSensitivityText(); };

    addAndMakeVisible (transientTool.value);
    configureLabel (transientTool.value, 8.0f, true);
    transientTool.value.setJustificationType (juce::Justification::right);
    transientTool.value.setColour (juce::Label::textColourId, juce::Colour (ui::ink));
    updateTransientSensitivityText();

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

void SampleEditorPanel::setSelection (const std::vector<EntryRef>& refs, EntryRef primary)
{
    stopTimer();
    sliderDragging = false;

    for (auto& set : pendingSet)
        set = false;

    selection.clear();

    for (const auto& ref : refs)
        if (entryFor (ref) != nullptr)
            selection.push_back (ref);

    primaryRef = primary;

    if (std::find (selection.begin(), selection.end(), primaryRef) == selection.end())
        primaryRef = selection.empty() ? EntryRef {} : selection.front();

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

void SampleEditorPanel::nextTransientClicked()
{
    if (selection.size() != 1 || onNextTransient == nullptr)
        return;

    onNextTransient (transientTool.sensitivity.getValue());
}

void SampleEditorPanel::updateTransientSensitivityText()
{
    const auto percent = juce::roundToInt (transientTool.sensitivity.getValue() * 100.0);
    transientTool.value.setText (juce::String ("SENSITIVITY ") + juce::String (percent) + "%",
                                 juce::dontSendNotification);
}

void SampleEditorPanel::refreshFromSelection()
{
    const auto count = (int) selection.size();

    if (count == 0)
    {
        waveform.setContent (nullptr, nullptr, 0);
        selectionLabel.setText ("NO SELECTION", juce::dontSendNotification);
        hintLabel.setText ("Select one sample for timing handles, or several for batch edits.",
                           juce::dontSendNotification);
        transientTool.button.setEnabled (false);

        for (auto* field : fields)
        {
            field->value.setText ("-", juce::dontSendNotification);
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

    const PlaylistEntry* single = count == 1 ? entryFor (selection.front()) : nullptr;

    if (count == 1)
    {
        if (single != nullptr)
        {
            selectionLabel.setText (single->displayName
                                        + (single->missing ? "  /  MISSING" : juce::String()),
                                    juce::dontSendNotification);
        }
        else
        {
            selectionLabel.setText ("1 SAMPLE SELECTED", juce::dontSendNotification);
        }
    }
    else
    {
        selectionLabel.setText (juce::String (count) + " SAMPLES SELECTED", juce::dontSendNotification);
    }

    hintLabel.setText (count > 1
                           ? "Batch edits change only the control you touch. Backspace needs one selected sample."
                           : "Drag Start / Stop. Backspace / Delete removes this entry, never the file.",
                       juce::dontSendNotification);

    transientTool.button.setEnabled (single != nullptr && single->sample != nullptr);

    if (single != nullptr)
    {
        if (single->sample != nullptr)
        {
            waveform.setContent (single->sample, &single->edit, 1);
        }
        else
        {
            waveform.setContent (nullptr, &single->edit, 1);
            waveform.setEmptyMessage ("MISSING MEDIA / " + single->error);
        }
    }
    else
    {
        std::vector<WaveformMultiEntry> entries;
        entries.reserve (selection.size());

        for (const auto& ref : selection)
        {
            const auto* entry = entryFor (ref);

            if (entry == nullptr)
                continue;

            WaveformMultiEntry item;
            item.sample = entry->sample;
            item.edit = entry->edit;
            item.primary = ref == primaryRef;

            if (entry->sample == nullptr)
                item.error = entry->error.isNotEmpty() ? entry->error : juce::String ("Missing media");

            entries.push_back (std::move (item));
        }

        waveform.setMultiContent (std::move (entries), count);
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
    auto swapValue = aggregateValue<bool> (selection, [&] (EntryRef r) { return editOf (r).swapChannels; });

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
            field.value.setText ("-", juce::dontSendNotification);
        }
    };

    applySlider (tune, tuneValue, formatTune (tuneValue.value), 0.0);
    applySlider (pan, panValue, formatPan (panValue.value), 0.0);
    applySlider (level, levelValue, formatDbShort (levelValue.value), 0.0);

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
    applyToggle (swap, swapValue, "SWAPPED", "NORMAL");
}

void SampleEditorPanel::paint (juce::Graphics& g)
{
    fillPanel (g, getLocalBounds().toFloat(), 20.0f);

    auto eyebrow = getLocalBounds().reduced (18, 12).removeFromTop (18).removeFromLeft (70);
    g.setFont (mono (8.0f, true));
    g.setColour (juce::Colour (ui::dim));
    g.drawText ("SAMPLE", eyebrow, juce::Justification::centredLeft, false);

    for (auto blockBounds : { topControlsBounds, bottomControlsBounds })
    {
        if (blockBounds.isEmpty())
            continue;

        auto block = blockBounds.toFloat();
        g.setColour (juce::Colour (ui::block));
        g.fillRoundedRectangle (block, 12.0f);
        g.setColour (juce::Colours::black.withAlpha (0.12f));
        g.drawHorizontalLine ((int) block.getY() + 1, block.getX() + 10.0f, block.getRight() - 10.0f);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.drawHorizontalLine ((int) block.getBottom() - 1, block.getX() + 10.0f,
                              block.getRight() - 10.0f);
    }
}

void SampleEditorPanel::resized()
{
    auto area = getLocalBounds().reduced (18, 12);
    auto header = area.removeFromTop (18);
    selectionLabel.setBounds (header.withTrimmedLeft (70));
    hintLabel.setBounds (getLocalBounds().reduced (18, 1).removeFromBottom (9));
    area.removeFromTop (6);

    auto controls = area.removeFromRight (juce::jlimit (270, 380,
                                                        juce::roundToInt ((float) area.getWidth() * 0.34f)));
    area.removeFromRight (16);
    waveform.setBounds (area);

    constexpr int gap = 8;
    topControlsBounds = controls.removeFromTop ((controls.getHeight() - gap) / 2);
    controls.removeFromTop (gap);
    bottomControlsBounds = controls;

    auto layoutKnobCell = [] (juce::Rectangle<int> cell, FieldWidgets& field, int maximumKnob)
    {
        field.title.setBounds (cell.removeFromTop (10));
        field.value.setBounds (cell.removeFromBottom (11));
        const auto knob = juce::jmin (cell.getWidth() - 2, cell.getHeight(), maximumKnob);
        field.slider.setBounds (cell.withSizeKeepingCentre (juce::jmax (16, knob),
                                                             juce::jmax (16, knob)));
    };

    auto top = topControlsBounds.reduced (8, 6);
    const auto toggleWidth = juce::jmin (70, top.getWidth() / 4);
    auto toggleArea = top.removeFromRight (toggleWidth);
    top.removeFromRight (6);

    FieldWidgets* knobFields[] = { &tune, &level, &pan };
    const auto columnWidth = top.getWidth() / 3;

    for (int i = 0; i < 3; ++i)
    {
        auto cell = i == 2
                        ? top
                        : top.removeFromLeft (columnWidth);
        layoutKnobCell (cell, *knobFields[i], 40);
    }

    auto layoutToggle = [] (juce::Rectangle<int> cell, FieldWidgets& field)
    {
        field.value.setBounds (cell.removeFromBottom (9));
        field.toggle.setBounds (cell.withSizeKeepingCentre (cell.getWidth(),
                                                             juce::jmin (20, cell.getHeight())));
    };

    layoutToggle (toggleArea.removeFromTop (toggleArea.getHeight() / 2), reverse);
    layoutToggle (toggleArea, swap);

    auto bottom = bottomControlsBounds.reduced (8, 6);
    transientTool.title.setBounds (bottom.removeFromTop (10));
    auto valueRow = bottom.removeFromBottom (10);
    auto knobArea = bottom.removeFromRight (juce::jmin (42, bottom.getWidth() / 3));
    const auto knob = juce::jmin (knobArea.getWidth(), knobArea.getHeight(), 36);
    transientTool.sensitivity.setBounds (knobArea.withSizeKeepingCentre (knob, knob));
    transientTool.value.setBounds (valueRow);
    bottom.removeFromRight (6);
    auto buttonArea = bottom.removeFromRight (juce::jmin (86, bottom.getWidth()));
    transientTool.button.setBounds (buttonArea.withSizeKeepingCentre (buttonArea.getWidth(),
                                                                     juce::jmin (24, buttonArea.getHeight())));
}

//==============================================================================
CadencePanel::CadencePanel (ShooterAudioProcessor& processor)
{
    addAndMakeVisible (rate);
    addAndMakeVisible (hold);
    addAndMakeVisible (title);
    addAndMakeVisible (value);
    addAndMakeVisible (note);

    rate.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    rate.setRotaryParameters (juce::degreesToRadians (225.0f),
                              juce::degreesToRadians (495.0f), true);
    rate.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    rate.setMouseDragSensitivity (160);
    rate.setTooltip ("Trigger rate for a held note, 0.5 to 30 Hz.");

    rateAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processor.getValueTreeState(), ShooterAudioProcessor::rateId, rate);

    hold.setClickingTogglesState (true);
    hold.getProperties().set ("underline", true);
    hold.setTooltip ("On: holding a note repeats hits at this cadence. Off: one hit per note.");
    hold.onClick = [this] { updateHoldText(); };

    holdAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.getValueTreeState(), ShooterAudioProcessor::holdRepeatId, hold);

    title.setText ("Cadence", juce::dontSendNotification);
    title.setFont (bold (17.0f));
    title.setJustificationType (juce::Justification::centred);
    title.setColour (juce::Label::textColourId, juce::Colour (ui::heading));
    title.setInterceptsMouseClicks (false, false);

    value.setFont (mono (9.5f));
    value.setJustificationType (juce::Justification::centred);
    value.setColour (juce::Label::textColourId, juce::Colour (ui::dim));
    value.setInterceptsMouseClicks (false, false);

    note.setText ("Hold note / Pre-FX", juce::dontSendNotification);
    note.setFont (regular (8.5f));
    note.setJustificationType (juce::Justification::centred);
    note.setColour (juce::Label::textColourId, juce::Colour (ui::faint));
    note.setInterceptsMouseClicks (false, false);

    refresh();
}

void CadencePanel::paint (juce::Graphics& g)
{
    fillPanel (g, getLocalBounds().toFloat(), 20.0f);
}

void CadencePanel::resized()
{
    auto area = getLocalBounds().reduced (10, 10);
    const auto knob = juce::jmin (area.getWidth() - 6,
                                  juce::roundToInt ((float) area.getHeight() * 0.42f), 120);
    rate.setBounds (area.removeFromTop (juce::jmax (44, knob)).withSizeKeepingCentre (knob, knob));
    title.setBounds (area.removeFromTop (18));
    value.setBounds (area.removeFromTop (12));
    hold.setBounds (area.removeFromTop (24).reduced (8, 2));
    note.setBounds (area.removeFromTop (11));
}

void CadencePanel::refresh()
{
    value.setText (formatRate ((float) rate.getValue()), juce::dontSendNotification);
    updateHoldText();
}

void CadencePanel::updateHoldText()
{
    hold.setButtonText (hold.getToggleState() ? "HOLD: REPEAT" : "HOLD: ONE-SHOT");
}

//==============================================================================
ShooterAudioProcessorEditor::ShooterAudioProcessorEditor (ShooterAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p), store (p.getStore()),
      sampleEditor (p.getStore()), cadencePanel (p), fxChain (*this), presetBar()
{
    lookAndFeel.setColour (juce::ResizableWindow::backgroundColourId, juce::Colour (ui::canvas));
    setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (presetBar);
    presetBar.onSaveAs = [this] { promptSavePreset(); };
    presetBar.onLoad = [this] (const juce::File& file) { loadPresetFile (file); };
    presetBar.onRefresh = [this]
    {
        refreshPresetList();
        presetBar.setStatus ("Library refreshed", false);
    };

    addAndMakeVisible (playlistsButton);
    playlistsButton.setTooltip ("Add a playlist or switch the active one");
    playlistsButton.onClick = [this] { showPlaylistsMenu(); };

    addAndMakeVisible (laneViewport);
    laneViewport.setScrollBarsShown (false, true);
    laneViewport.setScrollBarThickness (8);
    laneViewport.setOpaque (false);
    laneViewport.getHorizontalScrollBar().setColour (juce::ScrollBar::backgroundColourId,
                                                     juce::Colours::transparentBlack);
    laneViewport.getHorizontalScrollBar().setColour (juce::ScrollBar::thumbColourId,
                                                     juce::Colour (0xff92949a));

    addAndMakeVisible (fxChain);
    addAndMakeVisible (sampleEditor);
    addAndMakeVisible (cadencePanel);
    sampleEditor.onEdit = [this] (EditField field, double value) { applySelectionEdit (field, value); };
    sampleEditor.onNextTransient = [this] (double sensitivity) { applyNextTransient (sensitivity); };

    addAndMakeVisible (gainLabel);
    addAndMakeVisible (gainValue);
    addAndMakeVisible (gainSlider);

    gainLabel.setText ("Output", juce::dontSendNotification);
    gainLabel.setFont (medium (10.0f));
    gainLabel.setJustificationType (juce::Justification::centred);
    gainLabel.setColour (juce::Label::textColourId, juce::Colour (ui::ink));
    gainLabel.setInterceptsMouseClicks (false, false);

    gainValue.setFont (mono (8.5f));
    gainValue.setJustificationType (juce::Justification::centred);
    gainValue.setColour (juce::Label::textColourId, juce::Colour (ui::dim));
    gainValue.setInterceptsMouseClicks (false, false);

    gainSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    gainSlider.setRotaryParameters (juce::degreesToRadians (225.0f),
                                    juce::degreesToRadians (495.0f), true);
    gainSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    gainSlider.setMouseDragSensitivity (160);
    gainSlider.setTooltip ("Kit output level. Double-click to reset to 0 dB.");
    gainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processor.getValueTreeState(), ShooterAudioProcessor::gainId, gainSlider);
    gainSlider.onValueChange = [this] { updateGainValue(); };

    addAndMakeVisible (footerLabel);
    footerLabel.setFont (regular (9.0f));
    footerLabel.setJustificationType (juce::Justification::centredLeft);
    footerLabel.setColour (juce::Label::textColourId, juce::Colour (ui::dim));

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
    g.fillAll (juce::Colour (ui::canvas));

    juce::ColourGradient frameGradient (juce::Colour (ui::frameTop), 0.0f, (float) frameBounds.getY(),
                                        juce::Colour (ui::frameBottom), 0.0f,
                                        (float) frameBounds.getBottom(), false);
    g.setGradientFill (frameGradient);
    g.fillRoundedRectangle (frameBounds.toFloat(), 22.0f);

    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.drawHorizontalLine (frameBounds.getY() + 1, (float) frameBounds.getX() + 22.0f,
                          (float) frameBounds.getRight() - 22.0f);
    g.setColour (juce::Colour (0xff888886).withAlpha (0.6f));
    g.drawHorizontalLine (frameBounds.getBottom() - 1, (float) frameBounds.getX() + 22.0f,
                          (float) frameBounds.getRight() - 22.0f);
    g.setColour (juce::Colour (0xffc9cdd2));
    g.drawRoundedRectangle (frameBounds.toFloat().reduced (0.5f), 22.0f, 1.0f);

    auto header = frameBounds.reduced (20, 12).removeFromTop (62);

    auto wordmarkArea = header.removeFromLeft (juce::jmin (280, header.getWidth() / 3));
    g.setColour (juce::Colour (ui::heading));
    g.setFont (black (42.0f).withHorizontalScale (1.18f));
    g.drawText ("Shooter", wordmarkArea.withTrimmedBottom (14), juce::Justification::bottomLeft, false);

    g.setColour (juce::Colour (ui::dim));
    g.setFont (regular (11.0f));
    g.drawText ("By Arthur Kowskii", wordmarkArea.removeFromBottom (13),
                juce::Justification::topLeft, false);

    const juce::String kitTag ("KIT");
    const juce::String kitName ("Impact layers");
    const juce::String kitVersion ("V0.3.6");
    const auto tagWidth = juce::GlyphArrangement::getStringWidthInt (mono (7.5f, true), kitTag);
    const auto nameWidth = juce::GlyphArrangement::getStringWidthInt (bold (11.0f), kitName);
    const auto versionWidth = juce::GlyphArrangement::getStringWidthInt (mono (7.5f, true), kitVersion);
    const auto badgeWidth = tagWidth + nameWidth + versionWidth + 42;
    auto badge = juce::Rectangle<int> (header.getCentreX() - badgeWidth / 2, 18,
                                       badgeWidth, 24).toFloat();
    g.setColour (juce::Colour (0xffeaeaed));
    g.fillRoundedRectangle (badge, 8.0f);
    g.setColour (juce::Colour (ui::border).withAlpha (0.55f));
    g.drawRoundedRectangle (badge, 8.0f, 1.0f);

    auto badgeInner = badge.toNearestInt().reduced (10, 0);
    g.setFont (mono (7.5f, true));
    g.setColour (juce::Colour (ui::faint));
    g.drawText (kitTag, badgeInner.removeFromLeft (tagWidth), juce::Justification::centredLeft, false);
    badgeInner.removeFromLeft (7);
    g.setFont (bold (11.0f));
    g.setColour (juce::Colour (ui::ink));
    g.drawText (kitName, badgeInner.removeFromLeft (nameWidth), juce::Justification::centredLeft, false);
    badgeInner.removeFromLeft (7);
    g.setFont (mono (7.5f, true));
    g.setColour (juce::Colour (ui::faint));
    g.drawText (kitVersion, badgeInner, juce::Justification::centredLeft, false);

    auto tray = laneViewport.getBounds().toFloat();
    juce::ColourGradient trayGradient (juce::Colour (ui::trayTop), tray.getX(), tray.getY(),
                                       juce::Colour (ui::trayBottom), tray.getX(), tray.getBottom(),
                                       false);
    g.setGradientFill (trayGradient);
    g.fillRoundedRectangle (tray, 18.0f);
    g.setColour (juce::Colour (0xffc7cdd3));
    g.drawRoundedRectangle (tray.reduced (0.5f), 18.0f, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.5f));
    g.drawHorizontalLine ((int) tray.getY() + 1, tray.getX() + 18.0f, tray.getRight() - 18.0f);

    if (! contextBounds.isEmpty())
    {
        auto context = contextBounds;
        const juce::String eyebrow ("PLAYLIST ACTIVE");
        const auto eyebrowWidth = juce::GlyphArrangement::getStringWidthInt (mono (7.5f, true), eyebrow);
        g.setFont (mono (7.5f, true));
        g.setColour (juce::Colour (ui::faint));
        g.drawText (eyebrow, context.removeFromLeft (eyebrowWidth),
                    juce::Justification::centredLeft, false);
        context.removeFromLeft (9);

        if (juce::isPositiveAndBelow (activePlaylist, store.getNumPlaylists()))
        {
            const auto name = store.getPlaylistName (activePlaylist);
            const auto nameWidth = juce::GlyphArrangement::getStringWidthInt (bold (12.0f), name);
            g.setFont (bold (12.0f));
            g.setColour (juce::Colour (ui::heading));
            g.drawText (name, context.removeFromLeft (nameWidth),
                        juce::Justification::centredLeft, false);
            context.removeFromLeft (12);
        }

        g.setFont (regular (9.0f));
        g.setColour (juce::Colour (ui::dim));
        g.drawText (contextSelectionText, context, juce::Justification::centredLeft, true);
    }
}

void ShooterAudioProcessorEditor::resized()
{
    frameBounds = getLocalBounds().reduced (12);
    auto area = frameBounds.reduced (20, 12);

    auto header = area.removeFromTop (62);
    auto output = header.removeFromRight (80);
    gainSlider.setBounds (output.removeFromTop (40).withSizeKeepingCentre (36, 36));
    gainLabel.setBounds (output.removeFromTop (11));
    gainValue.setBounds (output);

    auto kit = area.removeFromTop (24);
    playlistsButton.setBounds (kit.removeFromLeft (88).reduced (0, 1));
    kit.removeFromLeft (7);
    presetBar.setBounds (kit);
    area.removeFromTop (4);
    area.removeFromTop (6);

    auto footer = area.removeFromBottom (12);
    footerLabel.setBounds (footer);
    area.removeFromBottom (4);

    constexpr int minDeck = 180;
    constexpr int minSample = 182;
    constexpr int minFx = 250;
    constexpr int stackGaps = 24;
    const auto available = area.getHeight();
    const auto extra = juce::jmax (0, available - (minDeck + minSample + minFx + stackGaps));

    const auto deckHeight = minDeck + extra * 40 / 100;
    const auto sampleHeight = minSample + extra * 30 / 100;
    const auto fxHeight = minFx + extra * 30 / 100;

    auto deckArea = area.removeFromTop (deckHeight);
    laneViewport.setBounds (deckArea);
    area.removeFromTop (2);
    contextBounds = area.removeFromTop (14);
    area.removeFromTop (2);
    auto sampleArea = area.removeFromTop (sampleHeight);
    area.removeFromTop (6);
    fxChain.setBounds (area.removeFromTop (fxHeight));

    const auto cadenceWidth = juce::jlimit (150, 220,
                                            juce::roundToInt ((float) sampleArea.getWidth() * 0.185f));
    auto editorArea = sampleArea.removeFromLeft (sampleArea.getWidth() - cadenceWidth - 10);
    sampleArea.removeFromLeft (10);
    sampleEditor.setBounds (editorArea);
    cadencePanel.setBounds (sampleArea);

    if (laneStrip != nullptr)
    {
        laneStrip->setLaneHeight (deckArea.getHeight() - 4);
        laneStrip->setSize (juce::jmax (laneViewport.getWidth(), laneStrip->getPreferredWidth()),
                            deckArea.getHeight());
    }
}

void ShooterAudioProcessorEditor::timerCallback()
{
    updateHeaderState();
    cadencePanel.refresh();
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
    sampleEditor.setSelection (selectedRefs(), selection.getAnchor());

    if (laneStrip != nullptr)
        for (auto& lane : laneStrip->getLanes())
            lane->repaint();

    const auto count = selection.getCount();
    contextSelectionText = count == 0 ? juce::String ("No sample selected")
                                      : (count == 1 ? juce::String ("1 sample selected")
                                                    : juce::String (count) + " samples selected");

    juce::String fx;
    fx << "FX: " << (juce::isPositiveAndBelow (activePlaylist, store.getNumPlaylists())
                         ? store.getPlaylistName (activePlaylist) : juce::String ("-"))
       << " " << store.getNumFxSlots (activePlaylist) << "/" << maxFxSlots;

    footerLabel.setText (
        juce::String (store.getNumPlaylists()) + " playlists  \xc2\xb7  " + contextSelectionText
            + "  \xc2\xb7  " + fx
            + "  \xc2\xb7  Shift selects a range, Ctrl toggles across lanes. Edits apply on the next trigger.",
        juce::dontSendNotification);

    repaint();
}

void ShooterAudioProcessorEditor::updateHeaderState()
{
    updateGainValue();
}

void ShooterAudioProcessorEditor::updateGainValue()
{
    gainValue.setText (formatDbShort ((float) gainSlider.getValue()), juce::dontSendNotification);
}

void ShooterAudioProcessorEditor::laneClicked (int playlist, int row, juce::ModifierKeys modifiers)
{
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

bool ShooterAudioProcessorEditor::removeSelectedSample (int playlist)
{
    const auto refs = selectedRefs();

    if (refs.size() != 1 || refs.front().playlist != playlist)
        return false;

    const auto row = refs.front().row;

    if (! juce::isPositiveAndBelow (row, store.getNumFiles (playlist)))
        return false;

    selection.clear();
    store.removeFile (playlist, row);
    updateSelectionUI();
    return true;
}

void ShooterAudioProcessorEditor::applySelectionEdit (EditField field, double value)
{
    store.applyEdit (selectedRefs(), field, value);
    updateSelectionUI();
}

void ShooterAudioProcessorEditor::applyNextTransient (double sensitivity)
{
    const auto refs = selectedRefs();

    if (refs.size() != 1)
        return;

    double nextStart = 0.0;

    if (! store.findNextTransientStart (refs.front(), sensitivity, nextStart))
        return;

    applySelectionEdit (EditField::TrimStart, nextStart);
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

void ShooterAudioProcessorEditor::showPlaylistsMenu()
{
    juce::PopupMenu menu;

    for (int i = 0; i < store.getNumPlaylists(); ++i)
        menu.addItem (i + 1, store.getPlaylistName (i), true, i == activePlaylist);

    menu.addSeparator();
    menu.addItem (1000, "New playlist...");
    menu.addItem (1001, "Rename active...",
                  juce::isPositiveAndBelow (activePlaylist, store.getNumPlaylists())
                      && store.isCustomPlaylist (activePlaylist));
    menu.addItem (1002, "Remove active...",
                  juce::isPositiveAndBelow (activePlaylist, store.getNumPlaylists())
                      && store.isCustomPlaylist (activePlaylist));

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&playlistsButton),
                        [safe = juce::Component::SafePointer<ShooterAudioProcessorEditor> (this)]
                        (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            if (result >= 1 && result <= safe->store.getNumPlaylists())
                            {
                                safe->setActivePlaylist (result - 1);
                                return;
                            }

                            switch (result)
                            {
                                case 1000: safe->promptAddCustomPlaylist(); break;
                                case 1001: safe->promptRenamePlaylist (safe->activePlaylist); break;
                                case 1002: safe->promptRemovePlaylist (safe->activePlaylist); break;
                                default: break;
                            }
                        });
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
            safe->laneViewport.setViewPosition (juce::jmax (0, safe->laneStrip->getWidth()
                                                               - safe->laneViewport.getWidth()), 0);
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
