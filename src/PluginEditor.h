#pragma once

#include "Processor.h"
#include "Selection.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace shooter
{

class ShooterAudioProcessorEditor;

/** Shared native finish: light cast panels, satin caps with a visible sweep,
    and no tick marks. Bipolar controls get a centre reference. */
class ShooterLookAndFeel : public juce::LookAndFeel_V4
{
public:
    ShooterLookAndFeel();

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    juce::Font getPopupMenuFont() override;

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&,
                         bool shouldDrawButtonAsHighlighted,
                         bool shouldDrawButtonAsDown) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
};

/** One decoded row in the multi-selection waveform stack. Error rows carry no
    sample and no file name: only the decoder message, matching the approved
    prototype. */
struct WaveformMultiEntry
{
    std::shared_ptr<const Sample> sample;
    EditSettings edit;
    juce::String error;
    bool primary = false;
};

/** Waveform plot plus one shared time ruler directly underneath.

    A single selection draws the stereo waveform and both trim handles. A
    multiple selection draws a scrollable stack of mono waveforms on a common
    time scale, with no file names and no trim handles. The plot and ruler
    bounds are independent of the selection mode so the sample editor never
    changes height between single and multiple selections.
*/
class WaveformDisplay : public juce::Component
{
public:
    WaveformDisplay();

    void setContent (std::shared_ptr<const Sample> sample, const EditSettings* edit,
                     int selectionCount);
    void setMultiContent (std::vector<WaveformMultiEntry> entries, int selectionCount);
    void setEmptyMessage (juce::String message);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** Geometry is public to the native layout tests: the editor must not
        resize when the selection changes, and the ruler must stay adjacent. */
    juce::Rectangle<int> getPlotBounds() const;
    juce::Rectangle<int> getRulerBounds() const;
    int getVisibleTrimHandleCount() const noexcept;
    int getMultiRowCount() const noexcept { return (int) multiEntries.size(); }
    int getRulerLabelCount() const noexcept;

    std::function<void (double start, double end)> onTrimPreview;
    std::function<void (EditField handle, double value)> onTrimCommit;

private:
    enum class Handle { none, start, end };

    struct MultiRow
    {
        WaveformMultiEntry entry;
        std::vector<juce::Range<float>> peaks;
    };

    void rebuildPeaks();
    void rebuildMultiPeaks();
    void drawSingle (juce::Graphics&, juce::Rectangle<float> plot);
    void drawMulti (juce::Graphics&, juce::Rectangle<float> plot);
    void drawRuler (juce::Graphics&);
    void drawChannel (juce::Graphics&, const std::vector<juce::Range<float>>& peaks,
                      juce::Rectangle<float> area);
    float xForValue (double value, juce::Rectangle<float> plot) const;
    double valueForX (float x, juce::Rectangle<float> plot) const;
    Handle hitHandle (juce::Point<float> position) const;
    double durationSeconds() const;

    std::shared_ptr<const Sample> sample;
    EditSettings edit;
    bool hasEdit = false;
    int selectedCount = 0;
    juce::String emptyMessage { "Select a sample to edit" };

    std::vector<juce::Range<float>> peaksLeft;
    std::vector<juce::Range<float>> peaksRight;
    std::vector<MultiRow> multiEntries;
    int multiScroll = 0;

    Handle draggedHandle = Handle::none;
    double dragStart = 0.0;
    double dragEnd = 1.0;
    bool mouseOverHandle = false;
};

/** One playlist window in the deck. The header carries the active marker, the
    title and the engine's actual sequence mode. The row lead glyph swaps from a
    waveform to ">" for a selected entry, so selection is never colour-only. */
class PlaylistLane : public juce::Component,
                     public juce::FileDragAndDropTarget
{
public:
    PlaylistLane (int playlistIndex, ShooterAudioProcessorEditor& owner);
    ~PlaylistLane() override = default;

    static constexpr int preferredWidth = 168;
    static constexpr int rowHeight = 24;
    static constexpr int headerHeight = 40;
    static constexpr int footerHeight = 24;
    static constexpr int mixHeight = 52;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** Backspace or Delete removes the one explicitly selected entry of this
        lane. Modified keys are left to the host, and a key that merely bubbled
        up from a focused child control is ignored. Consumed even when it is a
        safe no-op, so the host cannot act on a Delete aimed at the list. */
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

    void refresh();
    int getPlaylistIndex() const noexcept { return index; }

    /** ">" for a selected row, "wave" otherwise. Paint and the UI tests share
        this so the non-colour selection cue is proven rather than assumed. */
    juce::String getRowLeadingGlyph (int row) const;

    /** Text of the ownership badge painted on this lane: "FX" when it owns the
        bottom strip, empty otherwise. Paint and the UI tests share this so the
        cue is proven to be text, not colour alone. */
    juce::String getFxOwnershipBadge() const;

private:
    juce::Rectangle<int> getHeaderBounds() const;
    juce::Rectangle<int> getRowsBounds() const;
    juce::Rectangle<int> getMixBounds() const;
    int rowAt (juce::Point<int> position) const;
    int maxScroll() const;
    void showHeaderMenu();
    void chooseFiles();
    void refreshMixWidgets();
    void commitVolume (float db);
    void commitPan (float pan);

    ShooterAudioProcessorEditor& owner;
    PlaylistStore& store;
    int index;
    int scrollOffset = 0;
    bool dragOver = false;
    bool updatingMix = false;
    juce::TextButton addButton { "+ Add" };
    juce::TextButton clearButton { "Clear" };
    juce::Slider volumeSlider;
    juce::Slider panSlider;
    juce::Label volumeLabel;
    juce::Label panLabel;
    juce::Label volumeValue;
    juce::Label panValue;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlaylistLane)
};

/** One insert device, laid out as a satin module with a smoked display plate.
    The rail keeps the real bypass / reorder / remove controls; there is no
    inert drag grip. */
class FxDeviceCard : public juce::Component
{
public:
    FxDeviceCard (int playlistIndex, int slotId, ShooterAudioProcessorEditor& owner);

    static constexpr int headerHeight = 26;
    static constexpr int minWidth = 232;
    static constexpr int wideWidth = 324;
    static constexpr int addWidth = 152;

    static int getWidthForType (EffectType type);
    static int getWidthForModel (EffectType type, int modelVersion);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void refresh();

    int getSlotId() const noexcept { return slotId; }
    int getPlaylistIndex() const noexcept { return playlist; }
    EffectType getType() const noexcept { return type; }
    int getModelVersion() const noexcept { return modelVersion; }
    bool isBypassed() const noexcept { return bypassed; }
    int getNumParamControls() const noexcept { return (int) params.size(); }

    juce::TextButton& getBypassButton() noexcept { return bypassButton; }
    juce::TextButton& getMoveEarlierButton() noexcept { return earlierButton; }
    juce::TextButton& getMoveLaterButton() noexcept { return laterButton; }
    juce::TextButton& getRemoveButton() noexcept { return removeButton; }
    juce::Slider& getParamSlider (int index);
    juce::Label& getParamValueLabel (int index);

    juce::Rectangle<int> getHeaderBounds() const;
    juce::Rectangle<int> getParamBounds (int index) const;
    juce::Rectangle<int> getPlateBounds() const;

private:
    void updateValueText();
    void commitParam (int index, double value);

    struct ParamWidgets
    {
        juce::Label title;
        juce::Slider slider;
        juce::Label value;
        int paramIndex = 0;
    };

    ShooterAudioProcessorEditor& owner;
    PlaylistStore& store;
    int playlist;
    int slotId;
    EffectType type = EffectType::none;
    int modelVersion = 0;
    bool bypassed = false;
    bool updating = false;

    juce::TextButton bypassButton { "ON" };
    juce::TextButton earlierButton { "<" };
    juce::TextButton laterButton { ">" };
    juce::TextButton removeButton { "X" };
    std::vector<std::unique_ptr<ParamWidgets>> params;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FxDeviceCard)
};

/** End-of-chain card: five explicit type buttons, all functional. */
class FxAddCard : public juce::Component
{
public:
    explicit FxAddCard (ShooterAudioProcessorEditor& owner);

    static constexpr int preferredWidth = 152;

    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();

    juce::TextButton& getAddButton (EffectType type);
    juce::Rectangle<int> getHeaderBounds() const;

private:
    ShooterAudioProcessorEditor& owner;
    std::array<juce::TextButton, 5> buttons;
    std::array<EffectType, 5> types;
    bool chainFull = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FxAddCard)
};

/** Full-width bottom rack. The lane name in the header is the only selector;
    cards scroll horizontally and never squeeze their controls. */
class FxChainStrip : public juce::Component
{
public:
    explicit FxChainStrip (ShooterAudioProcessorEditor& owner);

    void paint (juce::Graphics&) override;
    void resized() override;

    void refresh();
    int getActivePlaylist() const noexcept { return activePlaylist; }

    /** Read-only cue, e.g. "FX CHAIN / TRANSIENT". The editor tests assert it
        follows the clicked lane. */
    juce::String getHeaderTitleText() const;

    void revealSlot (int slotId);
    void collectRetired();

    int getNumCards() const noexcept { return (int) cards.size(); }
    FxDeviceCard* getCard (int order) const;
    FxDeviceCard* getCardForSlot (int slotId) const;
    FxAddCard& getAddCard() noexcept { return addCard; }

    int getCardsContentWidth() const noexcept { return cardsContent.getWidth(); }
    int getVisibleCardsWidth() const noexcept;
    juce::Viewport& getViewport() noexcept { return cardsViewport; }
    juce::Component& getCardsContent() noexcept { return cardsContent; }

private:
    void syncCards();
    void layoutCards();

    ShooterAudioProcessorEditor& owner;
    PlaylistStore& store;
    int activePlaylist = 0;

    juce::Label titleLabel;
    juce::Label countLabel;
    juce::Viewport cardsViewport;
    juce::Component cardsContent;
    std::vector<std::unique_ptr<FxDeviceCard>> cards;
    std::vector<std::unique_ptr<FxDeviceCard>> retiredCards;
    FxAddCard addCard;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FxChainStrip)
};

/** Kit-bar preset browser: one Presets menu, one current-preset label and a
    status line. Recall and save still go through the existing library. */
class PresetBar : public juce::Component
{
public:
    PresetBar();
    ~PresetBar() override = default;

    void setPresets (const juce::Array<PresetInfo>& presets, const juce::String& currentName);
    void setStatus (const juce::String& message, bool isError);
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onSaveAs;
    std::function<void (const juce::File&)> onLoad;
    std::function<void()> onRefresh;

private:
    void showMenu();

    juce::Array<PresetInfo> entries;
    juce::TextButton presetsButton { "Presets" };
    juce::Label presetLabel;
    juce::Label status;
    bool statusIsError = false;
};

/** Horizontally scrolled deck of playlist windows. */
class LaneStrip : public juce::Component
{
public:
    LaneStrip (ShooterAudioProcessorEditor& owner);
    ~LaneStrip() override = default;

    void rebuild();
    int getPreferredWidth() const;
    void setLaneHeight (int newHeight);
    void resized() override;
    void paint (juce::Graphics&) override;

    std::vector<std::unique_ptr<PlaylistLane>>& getLanes() noexcept { return lanes; }

private:
    class AddTile : public juce::Component
    {
    public:
        explicit AddTile (ShooterAudioProcessorEditor& owner);
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseEnter (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;

    private:
        ShooterAudioProcessorEditor& owner;
        bool hover = false;
    };

    ShooterAudioProcessorEditor& owner;
    std::vector<std::unique_ptr<PlaylistLane>> lanes;
    AddTile addTile;
    int laneHeight = 204;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LaneStrip)
};

/** Sample island: eyebrow and file name, waveform with its own ruler, and the
    real entry controls. Values that differ across a multi-selection read
    "MIXED" in text. */
class SampleEditorPanel : public juce::Component,
                          private juce::Timer
{
public:
    explicit SampleEditorPanel (PlaylistStore& store);
    ~SampleEditorPanel() override = default;

    void setSelection (const std::vector<EntryRef>& refs, EntryRef primary);
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void (EditField, double)> onEdit;
    std::function<void (double)> onNextTransient;

    juce::TextButton& getNextTransientButton() noexcept { return transientTool.button; }
    juce::Slider& getTransientSensitivitySlider() noexcept { return transientTool.sensitivity; }
    juce::Label& getTransientSensitivityValueLabel() noexcept { return transientTool.value; }
    juce::Label& getTransientTitleLabel() noexcept { return transientTool.title; }
    double getTransientSensitivity() const noexcept { return transientTool.sensitivity.getValue(); }

    WaveformDisplay& getWaveform() noexcept { return waveform; }
    juce::Label& getSelectionLabel() noexcept { return selectionLabel; }

private:
    void timerCallback() override;
    void queueEdit (EditField field, double value);
    void commitToggle (EditField field, double value);
    void nextTransientClicked();
    void updateTransientSensitivityText();
    void refreshFromSelection();
    const PlaylistEntry* entryFor (EntryRef ref) const;

    struct FieldWidgets
    {
        juce::Label title;
        juce::Label value;
        juce::Slider slider;
        juce::TextButton toggle;
        bool isToggle = false;
    };

    struct TransientTool
    {
        juce::Label title;
        juce::TextButton button { "NEXT" };
        juce::Slider sensitivity;
        juce::Label value;
    };

    PlaylistStore& store;
    std::vector<EntryRef> selection;
    EntryRef primaryRef;

    WaveformDisplay waveform;
    TransientTool transientTool;

    static constexpr double defaultTransientSensitivity = 0.5;

    FieldWidgets tune;
    FieldWidgets reverse;
    FieldWidgets pan;
    FieldWidgets level;
    FieldWidgets swap;
    std::array<FieldWidgets*, 5> fields;

    juce::Label selectionLabel;
    juce::Label hintLabel;
    juce::Rectangle<int> topControlsBounds;
    juce::Rectangle<int> bottomControlsBounds;

    std::array<double, 8> pendingValues {};
    std::array<bool, 8> pendingSet {};
    bool sliderDragging = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleEditorPanel)
};

/** Cadence island: the real repeat-rate parameter as one large rotary, and the
    real hold-repeat toggle. It belongs to the kit, not to the sample editor. */
class CadencePanel : public juce::Component
{
public:
    explicit CadencePanel (ShooterAudioProcessor& processor);
    ~CadencePanel() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();

    juce::Slider& getRateSlider() noexcept { return rate; }
    juce::TextButton& getHoldButton() noexcept { return hold; }

private:
    void updateHoldText();

    juce::Slider rate;
    juce::TextButton hold;
    juce::Label title;
    juce::Label value;
    juce::Label note;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> rateAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> holdAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CadencePanel)
};

class ShooterAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
{
public:
    explicit ShooterAudioProcessorEditor (ShooterAudioProcessor&);
    ~ShooterAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Lane interaction (called by PlaylistLane).
    void laneClicked (int playlist, int row, juce::ModifierKeys modifiers);
    void clearSelection();

    /** Removes the single selected entry of `playlist` from that playlist only.
        The file on disk, every other entry and every other playlist stay
        untouched. A multi-selection, a selection in another lane or a stale row
        is a safe no-op returning false. */
    bool removeSelectedSample (int playlist);

    void promptAddFiles (int playlist);
    void promptClearPlaylist (int playlist);
    void promptAddCustomPlaylist();
    void promptRenamePlaylist (int playlist);
    void promptRemovePlaylist (int playlist);

    /** Chooses which lane's chain the bottom strip edits. Tracked by lane id,
        not by row index, so deleting a playlist can never silently retarget
        the strip to a different lane. */
    void setActivePlaylist (int playlist);
    int getActivePlaylist() const noexcept { return activePlaylist; }
    int getActiveLaneId() const noexcept { return activeLaneId; }

    // Insert rack interaction.
    void selectRackSlot (int playlist, int slotId);
    bool isRackSlotSelected (int playlist, int slotId) const noexcept
    {
        return selectedRackPlaylist == playlist && selectedRackSlot == slotId;
    }
    int getSelectedRackPlaylist() const noexcept { return selectedRackPlaylist; }
    int getSelectedRackSlot() const noexcept { return selectedRackSlot; }

    bool addEffectToActivePlaylist (EffectType type);

    // Deterministic selection for the headless snapshot tool / QA.
    void selectEntriesForSnapshot (const std::vector<EntryRef>& refs);
    void selectRackSlotForSnapshot (int playlist, int slotId);

    PlaylistLane* getLaneForPlaylist (int playlist) const;

    bool isEntrySelected (EntryRef ref) const { return selection.contains (ref); }

    PlaylistStore& getStore() noexcept { return store; }
    FxChainStrip& getFxChain() noexcept { return fxChain; }
    SampleEditorPanel& getSampleEditor() noexcept { return sampleEditor; }
    CadencePanel& getCadence() noexcept { return cadencePanel; }

    juce::Rectangle<int> getPlaylistAreaBounds() const { return laneViewport.getBounds(); }
    juce::Rectangle<int> getSampleEditorBounds() const { return sampleEditor.getBounds(); }
    juce::Rectangle<int> getCadenceBounds() const { return cadencePanel.getBounds(); }
    juce::Rectangle<int> getFxChainBounds() const { return fxChain.getBounds(); }
    juce::Rectangle<int> getFooterBounds() const { return footerLabel.getBounds(); }
    juce::Rectangle<int> getContextBounds() const { return contextBounds; }

private:
    void timerCallback() override;
    void refreshAll();
    void rebuildLanes();
    void updateSelectionUI();
    void updateHeaderState();
    void resolveActivePlaylist();
    void applySelectionEdit (EditField field, double value);
    void applyNextTransient (double sensitivity);
    std::vector<int> laneRowCounts() const;
    std::vector<EntryRef> selectedRefs() const;
    juce::String structureSignature() const;
    void showPlaylistsMenu();
    void showNameDialog (const juce::String& title, const juce::String& initial,
                         std::function<void (const juce::String&)> onAccept);
    void refreshPresetList();
    void promptSavePreset();
    void loadPresetFile (const juce::File& file);
    void updateGainValue();

    ShooterAudioProcessor& processor;
    PlaylistStore& store;
    ShooterLookAndFeel lookAndFeel;

    SelectionModel selection;
    juce::Viewport laneViewport;
    std::unique_ptr<LaneStrip> laneStrip;

    SampleEditorPanel sampleEditor;
    CadencePanel cadencePanel;
    FxChainStrip fxChain;
    PresetBar presetBar;

    juce::TextButton playlistsButton { "Playlists" };
    juce::Slider gainSlider;
    juce::Label gainLabel;
    juce::Label gainValue;
    juce::Label footerLabel;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttachment;

    juce::Rectangle<int> frameBounds;
    juce::Rectangle<int> contextBounds;
    juce::String contextSelectionText;

    juce::String lastStructure;
    int lastPlaylistCount = 0;
    int selectedRackPlaylist = -1;
    int selectedRackSlot = -1;
    int activePlaylist = 0;
    int activeLaneId = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShooterAudioProcessorEditor)
};

} // namespace shooter
