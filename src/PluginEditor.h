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

/** Stereo waveform with draggable, labelled Start / End trim handles.

    Handles are only offered for a single selected entry. Dragging never touches
    the store: the panel commits one handle on mouse-up, so a gesture cannot
    create unbounded snapshots.
*/
class WaveformDisplay : public juce::Component
{
public:
    WaveformDisplay();

    void setContent (std::shared_ptr<const Sample> sample, const EditSettings* edit, int selectionCount);
    void setEmptyMessage (juce::String message);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    std::function<void (double start, double end)> onTrimPreview;
    std::function<void (EditField handle, double value)> onTrimCommit;

private:
    enum class Handle { none, start, end };

    void rebuildPeaks();
    juce::Rectangle<float> getWaveBounds() const;
    float xForValue (double value, juce::Rectangle<float> wave) const;
    double valueForX (float x, juce::Rectangle<float> wave) const;
    Handle hitHandle (juce::Point<float> position) const;

    std::shared_ptr<const Sample> sample;
    EditSettings edit;
    bool hasEdit = false;
    int selectedCount = 0;
    juce::String emptyMessage { "Select a sample to edit" };

    std::vector<juce::Range<float>> peaksLeft;
    std::vector<juce::Range<float>> peaksRight;

    Handle draggedHandle = Handle::none;
    double dragStart = 0.0;
    double dragEnd = 1.0;
    bool mouseOverHandle = false;
};

/** One horizontally scrolling playlist lane with its own volume/pan mixer row.

    The lane whose FX chain is shown in the bottom device strip carries an
    explicit `FX` badge and an outline, so the association between the top lane
    and the bottom rack is never colour-only. Any click on the lane surface
    (header, empty body or sample row) makes that lane the one the strip edits.
*/
class PlaylistLane : public juce::Component,
                     public juce::FileDragAndDropTarget
{
public:
    PlaylistLane (int playlistIndex, ShooterAudioProcessorEditor& owner);
    ~PlaylistLane() override = default;

    static constexpr int preferredWidth = 156;
    static constexpr int rowHeight = 22;
    static constexpr int headerHeight = 34;
    static constexpr int footerHeight = 26;
    static constexpr int mixHeight = 30;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    void refresh();
    int getPlaylistIndex() const noexcept { return index; }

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
    juce::TextButton addButton { "+" };
    juce::TextButton clearButton { "CLEAR" };
    juce::Slider volumeSlider;
    juce::Slider panSlider;
    juce::Label volumeLabel;
    juce::Label panLabel;
    juce::Label volumeValue;
    juce::Label panValue;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlaylistLane)
};

/** One insert device in the bottom strip, laid out like a compact hardware
    device rather than a row: title bar with the effect name and its own
    bypass / reorder / remove controls, then the effect's knobs inline.

    The card owns no DSP state. Every control writes through PlaylistStore with
    the slot id that was allocated when the slot was created, so reordering
    never moves filter memory into a different effect.
*/
class FxDeviceCard : public juce::Component
{
public:
    FxDeviceCard (int playlistIndex, int slotId, ShooterAudioProcessorEditor& owner);

    static constexpr int headerHeight = 26;
    static constexpr int minWidth = 232;
    static constexpr int wideWidth = 324;
    static constexpr int addWidth = 152;

    /** Width needed to lay every parameter out without clipping. */
    static int getWidthForType (EffectType type);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void refresh();

    int getSlotId() const noexcept { return slotId; }
    int getPlaylistIndex() const noexcept { return playlist; }
    EffectType getType() const noexcept { return type; }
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

/** Full-width bottom strip: a compact read-only label naming the lane whose
    chain is shown, that lane's devices in signal order, and the add card at the
    end. The lane is chosen by clicking it above; this strip has no selector of
    its own. Scrolls horizontally, never squeezes a card's controls.
*/
class FxChainStrip : public juce::Component
{
public:
    explicit FxChainStrip (ShooterAudioProcessorEditor& owner);

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Re-syncs cards with the store for the active playlist (ids, types and
        order). Existing cards are kept when their slot still exists, so a
        value edit never destroys the control the user is dragging. */
    void refresh();
    int getActivePlaylist() const noexcept { return activePlaylist; }

    /** The compact header text, e.g. "FX CHAIN / KICK". Read-only cue, never a
        control; the UI tests assert it follows the clicked lane. */
    juce::String getHeaderTitleText() const;

    void revealSlot (int slotId);

    /** Frees cards that were detached because their slot was removed. Only the
        editor timer calls this, never a card's own click handler. */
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

/** Compact header preset browser independent of the host. */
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
    juce::Array<PresetInfo> entries;
    juce::ComboBox combo;
    juce::TextButton saveButton { "SAVE AS" };
    juce::TextButton loadButton { "LOAD" };
    juce::TextButton refreshButton { "REFRESH" };
    juce::Label caption;
    juce::Label status;
    bool statusIsError = false;
};

/** The horizontally scrolled kit: playlist lanes only. Insert chains live in
    the full-width bottom strip, never in a column under a lane. */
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
    int laneHeight = 260;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LaneStrip)
};

/** Lower editor: waveform + trim handles on the left, parameters on the right.

    Values that differ across a multi-selection are written as "MIXED" text,
    never communicated by colour alone. Batch edits pass only the parameter the
    user touched to PlaylistStore::applyEdit.
*/
class SampleEditorPanel : public juce::Component,
                          private juce::Timer
{
public:
    SampleEditorPanel (PlaylistStore& store);
    ~SampleEditorPanel() override = default;

    void setSelection (const std::vector<EntryRef>& refs);
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void (EditField, double)> onEdit;

private:
    void timerCallback() override;
    void queueEdit (EditField field, double value);
    void commitToggle (EditField field, double value);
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

    PlaylistStore& store;
    std::vector<EntryRef> selection;

    WaveformDisplay waveform;

    FieldWidgets tune;
    FieldWidgets reverse;
    FieldWidgets pan;
    FieldWidgets level;
    FieldWidgets invert;
    FieldWidgets swap;
    std::array<FieldWidgets*, 6> fields;

    juce::Label selectionLabel;
    juce::Label mixedLabel;
    juce::Label hintLabel;

    std::array<double, 8> pendingValues {};
    std::array<bool, 8> pendingSet {};
    bool sliderDragging = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleEditorPanel)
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

    /** Appends one effect to the active lane, selects it and reveals it.
        Returns false when the chain is full or the lane is invalid. */
    bool addEffectToActivePlaylist (EffectType type);

    // Deterministic selection for the headless snapshot tool / QA.
    void selectEntriesForSnapshot (const std::vector<EntryRef>& refs);
    void selectRackSlotForSnapshot (int playlist, int slotId);

    /** The lane component for a playlist, or nullptr. QA and the snapshot tool
        use it to send a real mouse event through PlaylistLane::mouseDown, so the
        click routing itself is exercised rather than a setter. */
    PlaylistLane* getLaneForPlaylist (int playlist) const;

    bool isEntrySelected (EntryRef ref) const { return selection.contains (ref); }

    PlaylistStore& getStore() noexcept { return store; }
    FxChainStrip& getFxChain() noexcept { return fxChain; }

    juce::Rectangle<int> getPlaylistAreaBounds() const { return laneViewport.getBounds(); }
    juce::Rectangle<int> getSampleEditorBounds() const { return sampleEditor.getBounds(); }
    juce::Rectangle<int> getFxChainBounds() const { return fxChain.getBounds(); }
    juce::Rectangle<int> getFooterBounds() const { return footerLabel.getBounds(); }

private:
    void timerCallback() override;
    void refreshAll();
    void rebuildLanes();
    void updateSelectionUI();
    void updateHeaderState();
    void resolveActivePlaylist();
    void applySelectionEdit (EditField field, double value);
    std::vector<int> laneRowCounts() const;
    std::vector<EntryRef> selectedRefs() const;
    juce::String structureSignature() const;
    void showNameDialog (const juce::String& title, const juce::String& initial,
                         std::function<void (const juce::String&)> onAccept);
    void refreshPresetList();
    void promptSavePreset();
    void loadPresetFile (const juce::File& file);

    ShooterAudioProcessor& processor;
    PlaylistStore& store;
    juce::LookAndFeel_V4 lookAndFeel;

    SelectionModel selection;
    juce::Viewport laneViewport;
    std::unique_ptr<LaneStrip> laneStrip;

    SampleEditorPanel sampleEditor;
    FxChainStrip fxChain;
    PresetBar presetBar;

    juce::TextButton repeatButton { "Hold: Repeat" };
    juce::Slider rateSlider;
    juce::Slider gainSlider;
    juce::Label rateLabel;
    juce::Label gainLabel;
    juce::Label footerLabel;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> repeatAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> rateAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttachment;

    juce::String lastStructure;
    int lastPlaylistCount = 0;
    int selectedRackPlaylist = -1;
    int selectedRackSlot = -1;
    int activePlaylist = 0;
    int activeLaneId = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShooterAudioProcessorEditor)
};

} // namespace shooter
