#include "Processor.h"
#include <BinaryData.h>
#include <cmath>
#include <optional>
#include <utility>

namespace
{
using Browser = juce::WebBrowserComponent;
using shooter::EditField;
using shooter::EntryRef;
using shooter::ShooterAudioProcessor;

juce::var object (std::initializer_list<std::pair<juce::Identifier, juce::var>> properties)
{
    auto result = juce::var (new juce::DynamicObject());
    for (const auto& [name, value] : properties)
        result.getDynamicObject()->setProperty (name, value);
    return result;
}

juce::var playlistEditResult (const shooter::PlaylistEditResult& result)
{
    return object ({ { "ok", result.ok },
                     { "index", result.index },
                     { "name", result.name },
                     { "code", shooter::PlaylistEditResult::errorCode (result.error) },
                     { "message", shooter::PlaylistEditResult::describe (result.error) } });
}

// WebView2 keeps an HTTP cache in the user data folder. Every asset URL carries
// the plugin version, so a new build can never be served the previous editor.
juce::String versioned (const juce::String& asset)
{
    return asset + "?v=" + JucePlugin_VersionString;
}

juce::String withoutQuery (const juce::String& url)
{
    return url.upToFirstOccurrenceOf ("?", false, false);
}

std::optional<Browser::Resource> resource (const juce::String& path)
{
    const auto bytes = [] (const char* data, int size)
    {
        auto* begin = reinterpret_cast<const std::byte*> (data);
        return std::vector<std::byte> (begin, begin + size);
    };
    const auto clean = withoutQuery (path);
    if (clean == "/native-bridge.js")
        return Browser::Resource { bytes (ShooterWebAssets::nativebridge_js,
                                          ShooterWebAssets::nativebridge_jsSize), "text/javascript" };
    if (clean == "/preset-browser.js")
        return Browser::Resource { bytes (ShooterWebAssets::presetbrowser_js,
                                          ShooterWebAssets::presetbrowser_jsSize), "text/javascript" };
    if (clean == "/preset-browser.css")
        return Browser::Resource { bytes (ShooterWebAssets::presetbrowser_css,
                                          ShooterWebAssets::presetbrowser_cssSize), "text/css" };
    if (clean == "/" || clean == "/index.html")
    {
        auto page = juce::String::fromUTF8 (ShooterWebAssets::shooterkit_html,
                                           ShooterWebAssets::shooterkit_htmlSize);
        // Keep the approved HTML asset intact; the adapter owns host-specific behaviour.
        page = page.replace ("loadPersistedPresets();", "")
                   .replace ("label:'Output',min:-60,max:6,value:0", "label:'Output',min:-24,max:12,value:0,step:.1")
                   .replace ("<main>", "<link rel='stylesheet' href='" + versioned ("preset-browser.css")
                                            + "'>\n<main>")
                   .replace ("</html>", "<script src='" + versioned ("preset-browser.js")
                                            + "'></script>\n<script src='" + versioned ("native-bridge.js")
                                            + "'></script>\n</html>");
        return Browser::Resource { bytes (page.toRawUTF8(), (int) page.getNumBytesAsUTF8()), "text/html" };
    }
    return std::nullopt;
}

Browser::Options browserOptions()
{
    auto options = Browser::Options {}.withNativeIntegrationEnabled().withResourceProvider (resource);
   #if JUCE_WINDOWS
    options = options.withBackend (Browser::Options::Backend::webview2)
                     .withWinWebView2Options (Browser::Options::WinWebView2 {}
                         .withUserDataFolder (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                             .getChildFile ("Kowskii").getChildFile ("ShooterWebView")));
   #endif
    return options;
}

// All invocation happens on the editor/message thread. The existing processor
// remains the owner of state, decoded PCM, parameters, and MIDI/audio playback.
class WebEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit WebEditor (ShooterAudioProcessor& p)
        : AudioProcessorEditor (p), processor (p), store (p.getStore()),
          browser (browserOptions().withNativeFunction ("shooter", [this] (const auto& args, auto done)
              { done (invoke (args)); }))
    {
        addAndMakeVisible (browser);
        setResizable (true, true);
        setResizeLimits (900, 720, 2000, 1500);
        const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const auto work = display != nullptr ? display->userArea
                                             : juce::Rectangle<int> (0, 0, 1440, 900);
        setSize (juce::jlimit (900, 1130, work.getWidth() - 40),
                 juce::jlimit (720, 820, work.getHeight() - 100));
        browser.goToURL (Browser::getResourceProviderRoot() + versioned ("index.html"));
        startTimerHz (10);
    }

    ~WebEditor() override
    {
        stopTimer();
        processor.getEngine().setPreviewHeld (false);
        for (size_t i = 0; i < parameters.size(); ++i)
            if (gestures[i]) parameter ((int) i)->endChangeGesture();
    }

    void resized() override { browser.setBounds (getLocalBounds()); }

private:
    class LocalBrowser final : public Browser
    {
    public:
        using Browser::Browser;
        bool pageAboutToLoad (const juce::String& url) override
        {
            const auto root = getResourceProviderRoot();
            const auto clean = withoutQuery (url);
            return clean == root || clean == root + "index.html" || url == "about:blank";
        }
        void newWindowAttemptingToLoad (const juce::String&) override {}
    };

    static juce::String collectionIdForPresetId (const juce::String& id)
    {
        if (id.startsWith ("root:"))
            return "root";

        if (id.startsWith ("folder:"))
        {
            const auto rest = id.substring (7);
            const auto slash = rest.indexOfChar ('/');

            if (slash > 0)
                return "folder:" + rest.substring (0, slash);
        }

        return {};
    }

    static int index (const juce::var& v)
    {
        return v.isInt() && (int) v >= 0 ? (int) v : -1;
    }

    static std::optional<double> number (const juce::var& v)
    {
        if (! (v.isDouble() || v.isInt())) return std::nullopt;
        const auto x = (double) v;
        return std::isfinite (x) ? std::optional<double> (x) : std::nullopt;
    }

    juce::RangedAudioParameter* parameter (int i)
    {
        return juce::isPositiveAndBelow (i, (int) parameters.size())
            ? processor.getValueTreeState().getParameter (parameters[(size_t) i]) : nullptr;
    }

    juce::var globals()
    {
        juce::Array<juce::var> result;
        for (int i = 0; i < (int) parameters.size(); ++i)
            if (auto* p = parameter (i)) result.add (p->convertFrom0to1 (p->getValue()));
        return result;
    }

    void timerCallback() override
    {
        if (previewHeartbeat > 0 && (! isShowing()
            || juce::Time::getMillisecondCounterHiRes() - previewHeartbeat > 1000.0))
        {
            processor.getEngine().setPreviewHeld (false);
            previewHeartbeat = 0;
        }
        auto next = globals();
        if (next == lastGlobals) return;
        lastGlobals = next;
        browser.emitEventIfBrowserIsVisible ("shooter-globals", next);
    }

    juce::var snapshot()
    {
        juce::Array<juce::var> lanes;
        for (int lane = 0; lane < store.getNumPlaylists(); ++lane)
        {
            juce::Array<juce::var> rows;
            for (int row = 0; row < store.getNumFiles (lane); ++row)
                if (const auto* e = store.getEntry (lane, row))
                    rows.add (object ({ { "name", e->displayName }, { "missing", e->missing } }));
            juce::Array<juce::var> rack;
            for (int i = 0; i < store.getNumFxSlots (lane); ++i)
                if (const auto* slot = store.getFxSlot (lane, i))
                {
                    const auto& desc = shooter::getEffectDescriptorForModel (slot->type,
                                                                            slot->modelVersion);
                    juce::Array<juce::var> params;
                    juce::Array<juce::var> values;

                    for (int j = 0; j < desc.numParams; ++j)
                    {
                        const auto& info = desc.params[(size_t) j];
                        params.add (object ({ { "id", info.id }, { "label", info.label },
                                              { "min", info.minValue }, { "max", info.maxValue },
                                              { "default", info.defaultValue },
                                              { "skew", info.skew }, { "unit", info.unit } }));
                        values.add (slot->param (j));
                    }

                    rack.add (object ({ { "id", slot->id }, { "type", desc.id },
                                       { "modelVersion", slot->modelVersion },
                                       { "enabled", ! slot->bypassed }, { "params", params },
                                       { "values", values } }));
                }
            lanes.add (object ({ { "id", store.getLaneId (lane) },
                                { "name", store.getPlaylistName (lane) }, { "rows", rows }, { "rack", rack },
                                { "custom", store.isCustomPlaylist (lane) },
                                { "mode", store.getPlaylistMode (lane) == shooter::PlaylistMode::random
                                              ? "random" : "sequence" },
                                { "pan", store.getPlaylistPan (lane) },
                                { "volume", store.getPlaylistVolumeDb (lane) },
                                { "offsetMs", store.getPlaylistOffsetMs (lane) } }));
        }
        bool currentExists = false;
        const auto currentId = processor.getCurrentPresetId();

        if (currentId.isNotEmpty())
        {
            shooter::PresetInfo currentInfo;
            currentExists = processor.getPresetLibrary().find (currentId, currentInfo).ok;
        }

        return object ({ { "lanes", lanes }, { "globals", globals() },
                         { "limits", object ({ { "playlists", shooter::maxPlaylists },
                                              { "custom", shooter::maxPlaylists - shooter::numDefaultPlaylists },
                                              { "nameLength", shooter::PlaylistStore::maxPlaylistNameLength } }) },
                         { "version", JucePlugin_VersionString },
                         { "preset", processor.getCurrentPresetName() },
                         { "presetInfo", object ({ { "id", currentId },
                                                   { "name", processor.getCurrentPresetName() },
                                                   { "collection", processor.getCurrentPresetCollection() },
                                                   { "collectionId", collectionIdForPresetId (currentId) },
                                                   { "exists", currentExists } }) } });
    }

    juce::var libraryPayload()
    {
        juce::Array<juce::var> collections;

        for (const auto& collection : processor.getPresetLibrary().listCollections())
            collections.add (object ({ { "id", collection.id }, { "name", collection.name },
                                       { "isRoot", collection.isRoot },
                                       { "count", collection.presetCount } }));

        juce::Array<juce::var> presets;
        bool currentExists = false;
        const auto currentId = processor.getCurrentPresetId();

        for (const auto& preset : processor.getPresetLibrary().scan())
        {
            juce::Array<juce::var> tags;
            for (const auto& tag : preset.tags)
                tags.add (tag);

            presets.add (object ({ { "id", preset.id },
                                   { "collectionId", preset.collectionId },
                                   { "collection", preset.collection },
                                   { "name", preset.name },
                                   { "tags", tags },
                                   { "favorite", preset.favorite },
                                   { "author", preset.author },
                                   { "description", preset.description },
                                   { "valid", preset.valid },
                                   { "modified", (double) preset.modified.toMilliseconds() } }));

            if (preset.id == currentId)
                currentExists = true;
        }

        return object ({ { "collections", collections }, { "presets", presets },
                         { "current", object ({ { "id", currentId },
                                                { "name", processor.getCurrentPresetName() },
                                                { "collection", processor.getCurrentPresetCollection() },
                                                { "collectionId", collectionIdForPresetId (currentId) },
                                                { "exists", currentExists } }) } });
    }

    static juce::var invalidArguments (const juce::String& message)
    {
        return object ({ { "ok", false }, { "code", "invalid-argument" },
                         { "message", message } });
    }

    juce::var presetOperationResult (const shooter::PresetResult& result, bool includeLibrary = true)
    {
        auto value = object ({ { "ok", result.ok },
                               { "code", result.errorCode() },
                               { "message", result.message },
                               { "id", result.id },
                               { "name", result.name },
                               { "collectionId", result.collectionId },
                               { "collection", result.collection } });

        if (includeLibrary)
            value.getDynamicObject()->setProperty ("library", libraryPayload());

        return value;
    }

    juce::var loadPresetById (const juce::String& id)
    {
        shooter::PresetInfo info;

        if (! processor.getPresetLibrary().find (id, info).ok)
            return object ({ { "ok", false }, { "code", "not-found" },
                             { "message", "Preset not found" } });

        if (! info.valid)
            return object ({ { "ok", false }, { "code", "invalid-preset" },
                             { "message", "This preset file is not readable" } });

        const auto result = processor.loadPreset (info.file);

        if (result.failed())
            return object ({ { "ok", false }, { "code", "invalid-preset" },
                             { "message", result.getErrorMessage() } });

        return object ({ { "ok", true }, { "snapshot", snapshot() },
                         { "library", libraryPayload() } });
    }

    juce::var waveform (EntryRef ref)
    {
        const auto* e = store.getEntry (ref.playlist, ref.row);
        if (e == nullptr || e->sample == nullptr || e->missing) return {};
        const auto& sample = *e->sample;
        const auto frames = sample.buffer.getNumSamples();
        const auto duration = sample.lengthSeconds();
        if (frames <= 0 || duration <= 0.0) return {};
        const auto columns = std::min (frames, 700);
        juce::Array<juce::var> peaks;
        for (int i = 0; i < columns; ++i)
        {
            float lo = 0.0f, hi = 0.0f;
            for (int c = 0; c < sample.buffer.getNumChannels(); ++c)
            {
                const auto start = (int) ((int64_t) i * frames / columns);
                const auto end = (int) ((int64_t) (i + 1) * frames / columns);
                const auto range = sample.buffer.findMinMax (c, start, end - start);
                lo = std::min (lo, range.getStart());
                hi = std::max (hi, range.getEnd());
            }
            peaks.add (lo);
            peaks.add (hi);
        }
        return object ({ { "pcm", peaks }, { "rate", 2.0 * columns / duration },
                         { "start", e->edit.start }, { "stop", e->edit.end },
                         { "tune", e->edit.tuneSemitones }, { "level", e->edit.levelDb },
                         { "reverse", e->edit.reverse } });
    }

    juce::var invoke (const juce::Array<juce::var>& a)
    {
        if (a.isEmpty() || ! a[0].isString()) return {};
        const auto op = a[0].toString();
        if (op.startsWith ("drop-")) return handleDrop (op, a);
        if (op == "preview" && a.size() == 2 && a[1].isBool())
        {
            const auto held = (bool) a[1];
            previewHeartbeat = held ? juce::Time::getMillisecondCounterHiRes() : 0;
            processor.getEngine().setPreviewHeld (held);
            return true;
        }
        if (op == "snapshot") return snapshot();
        if (op == "wave" && a.size() == 3) return waveform ({ index (a[1]), index (a[2]) });
        if (op == "global" && a.size() == 4)
        {
            const int i = index (a[1]);
            const auto value = number (a[2]);
            if (auto* p = parameter (i); p != nullptr && value && a[3].isString())
            {
                auto& active = gestures[(size_t) i];
                const auto phase = a[3].toString();
                if (phase == "end")
                {
                    if (active) p->endChangeGesture();
                    active = false;
                }
                else if (phase == "change" || phase == "drag")
                {
                    if (! active) p->beginChangeGesture();
                    p->setValueNotifyingHost (p->convertTo0to1 ((float) *value));
                    if (phase == "change" && ! active) p->endChangeGesture();
                    if (phase == "drag") active = true;
                }
            }
            return {};
        }
        if (op == "edit" && a.size() == 4 && a[2].isArray())
        {
            const int field = index (a[1]);
            auto value = number (a[3]);
            std::vector<EntryRef> refs;
            for (const auto& pair : *a[2].getArray())
                if (auto* indices = pair.getArray(); indices != nullptr && indices->size() == 2)
                {
                    const EntryRef ref { index ((*indices)[0]), index ((*indices)[1]) };
                    if (ref.isValid()) refs.push_back (ref);
                }
            if (value && juce::isPositiveAndBelow (field, 8))
                return store.applyEdit (refs, static_cast<EditField> (field), *value);
            return false;
        }
        if (op == "mix" && a.size() == 4)
        {
            const auto value = number (a[3]);
            if (! value) return false;

            const int lane = index (a[1]);

            switch (index (a[2]))
            {
                case 0: return store.setPlaylistPan (lane, (float) *value);
                case 1: return store.setPlaylistVolume (lane, (float) *value);
                case 2: return store.setPlaylistOffsetMs (lane, *value);
                default: return false;
            }
        }
        if (op == "clear" && a.size() == 2) store.clear (index (a[1]));
        if (op == "remove" && a.size() == 3) store.removeFile (index (a[1]), index (a[2]));
        if (op == "playlist-add" && a.size() == 2 && a[1].isString())
            return playlistEditResult (store.addCustomPlaylistChecked (a[1].toString()));
        if (op == "playlist-rename" && a.size() == 3 && a[2].isString())
            return playlistEditResult (store.renamePlaylistChecked (index (a[1]), a[2].toString()));
        if (op == "playlist-remove" && a.size() == 2)
        {
            const int lane = index (a[1]);
            shooter::PlaylistEditResult result;

            if (! juce::isPositiveAndBelow (lane, store.getNumPlaylists()))
                result.error = shooter::PlaylistEditError::invalidPlaylist;
            else if (! store.isCustomPlaylist (lane))
                result.error = shooter::PlaylistEditError::notCustom;
            else if (store.removePlaylist (lane))
            {
                result.ok = true;
                result.index = lane;
            }
            else
                result.error = shooter::PlaylistEditError::failed;

            return playlistEditResult (result);
        }
        if (op == "playlist-mode" && a.size() == 3 && a[2].isString())
        {
            const int lane = index (a[1]);
            const auto requested = a[2].toString().equalsIgnoreCase ("random")
                                       ? shooter::PlaylistMode::random
                                       : shooter::PlaylistMode::sequence;
            const bool ok = store.setPlaylistMode (lane, requested);
            return object ({ { "ok", ok },
                             { "index", lane },
                             { "mode", store.getPlaylistMode (lane) == shooter::PlaylistMode::random
                                           ? "random" : "sequence" },
                             { "message", ok ? juce::String() : "Playlist not found" } });
        }
        if (op == "presets")
        {
            juce::Array<juce::var> names;
            for (const auto& entry : processor.getPresetLibrary().scan())
                names.add (object ({ { "name", entry.name }, { "group", entry.collection } }));
            return names;
        }
        if (op == "preset-library" || op == "preset-refresh")
            return libraryPayload();
        if (op == "preset-load" && a.size() == 2 && a[1].isString())
            return loadPresetById (a[1].toString());
        if (op == "preset-load" && a.size() == 3 && a[1].isString() && a[2].isString())
        {
            for (const auto& entry : processor.getPresetLibrary().scan())
                if (entry.collection == a[1].toString() && entry.name == a[2].toString())
                    return loadPresetById (entry.id);

            return object ({ { "ok", false }, { "code", "not-found" },
                             { "message", "Preset not found" } });
        }
        if (op == "preset-save-as" && a.size() == 4 && a[1].isString() && a[2].isString()
            && a[3].isBool())
        {
            return presetOperationResult (processor.saveCurrentPresetAs (a[1].toString(),
                                                                         a[2].toString(),
                                                                         (bool) a[3]));
        }
        if (op == "preset-duplicate" && (a.size() == 2 || a.size() == 3) && a[1].isString()
            && (a.size() == 2 || a[2].isString()))
        {
            return presetOperationResult (processor.duplicatePreset (
                a[1].toString(), a.size() == 3 ? a[2].toString() : juce::String()));
        }
        if (op == "preset-rename" && a.size() == 3 && a[1].isString() && a[2].isString())
            return presetOperationResult (processor.renamePreset (a[1].toString(),
                                                                  a[2].toString()));
        if (op == "preset-move" && a.size() == 3 && a[1].isString() && a[2].isString())
            return presetOperationResult (processor.movePreset (a[1].toString(),
                                                                a[2].toString()));
        if (op == "preset-meta" && a.size() == 6 && a[1].isString() && a[2].isArray()
            && a[3].isBool() && a[4].isString() && a[5].isString())
        {
            shooter::PresetMetadata metadata;
            metadata.favorite = (bool) a[3];
            metadata.author = a[4].toString();
            metadata.description = a[5].toString();

            for (const auto& tag : *a[2].getArray())
            {
                if (! tag.isString())
                    return invalidArguments ("Tags must be strings");

                metadata.tags.add (tag.toString());
            }

            return presetOperationResult (processor.updatePresetMetadata (a[1].toString(),
                                                                          metadata));
        }
        if (op == "collection-create" && a.size() == 2 && a[1].isString())
            return presetOperationResult (processor.createPresetCollection (a[1].toString()));
        if (op == "collection-rename" && a.size() == 3 && a[1].isString() && a[2].isString())
            return presetOperationResult (processor.renamePresetCollection (a[1].toString(),
                                                                            a[2].toString()));
        if (op == "preset-save" && a.size() == 3 && a[1].isString() && a[2].isString())
        {
            const auto result = processor.savePreset (a[1].toString(), a[2].toString());
            return result.wasOk() ? snapshot() : juce::var (result.getErrorMessage());
        }
        if (op == "fx-add" && a.size() == 3 && a[2].isString())
        {
            const int lane = index (a[1]);
            if (store.addFxSlot (lane, shooter::effectTypeFromId (a[2].toString())))
                if (const auto* slot = store.getFxSlot (lane, store.getNumFxSlots (lane) - 1))
                    return slot->id;
            return -1;
        }
        if (op == "fx-remove" && a.size() == 3)
            return store.removeFxSlot (index (a[1]), index (a[2]));
        if (op == "fx-move" && a.size() == 4 && a[3].isInt())
            return store.moveFxSlot (index (a[1]), index (a[2]), (int) a[3]);
        if (op == "fx-power" && a.size() == 4 && a[3].isBool())
            return store.setFxBypass (index (a[1]), index (a[2]), ! (bool) a[3]);
        if (op == "fx-param" && a.size() == 5)
            if (const auto value = number (a[4]))
                return store.setFxParam (index (a[1]), index (a[2]), index (a[3]), (float) *value);
        if (op == "next" && a.size() == 4)
        {
            const EntryRef ref { index (a[1]), index (a[2]) };
            double start = 0;
            if (const auto value = number (a[3]); value && store.findNextTransientStart (ref, *value, start))
            {
                store.applyEdit ({ ref }, EditField::TrimStart, start);
                return start;
            }
        }
        if (op == "browse" && a.size() == 2 && chooser == nullptr)
        {
            const int lane = index (a[1]);
            if (lane < 0 || lane >= store.getNumPlaylists()) return {};
            chooser = std::make_unique<juce::FileChooser> ("Add samples", juce::File {},
                                                          "*.wav;*.aif;*.aiff;*.flac;*.ogg");
            chooser->launchAsync (juce::FileBrowserComponent::openMode
                                       | juce::FileBrowserComponent::canSelectFiles
                                       | juce::FileBrowserComponent::canSelectMultipleItems,
                [safe = juce::Component::SafePointer<WebEditor> (this), lane] (const juce::FileChooser& selected)
                {
                    if (safe == nullptr) return;
                    juce::StringArray paths;
                    for (const auto& file : selected.getResults()) paths.add (file.getFullPathName());
                    safe->store.addFiles (lane, paths);
                    safe->browser.emitEventIfBrowserIsVisible ("shooter-snapshot", safe->snapshot());
                    safe->chooser.reset();
                });
        }
        return {};
    }

    juce::var handleDrop (const juce::String& op, const juce::Array<juce::var>& a)
    {
        if (op == "drop-cancel") { drop.reset(); return true; }
        if (op == "drop-start" && a.size() == 4 && a[2].isString())
        {
            drop.reset();
            const int lane = index (a[1]), size = index (a[3]);
            const auto name = juce::File::createLegalFileName (a[2].toString());
            if (lane < 0 || lane >= store.getNumPlaylists() || size <= 0 || size > 32 * 1024 * 1024
                || name.isEmpty() || name.length() > 180) return false;
            const auto root = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                .getChildFile ("ShooterKit").getChildFile ("Imported Audio");
            const auto file = root.getChildFile (juce::Uuid().toString()).getChildFile (name);
            if (! shooter::PlaylistStore::isSupportedFile (file)) return false;
            drop.emplace (lane, store.getLaneId (lane), size, file);
            return true;
        }
        if (! drop) return false;
        if (op == "drop-chunk" && a.size() == 2 && a[1].isString())
        {
            const auto data = a[1].toString();
            juce::MemoryOutputStream part;
            if (data.length() > 87384 || ! juce::Base64::convertFromBase64 (part, data)
                || part.getDataSize() == 0 || part.getDataSize() > 65536
                || drop->bytes.getSize() + part.getDataSize() > (size_t) drop->size)
            {
                drop.reset();
                return false;
            }
            drop->bytes.append (part.getData(), part.getDataSize());
            return true;
        }
        if (op != "drop-finish") return false;
        auto transfer = std::move (*drop);
        drop.reset();
        const auto lane = transfer.lane;
        if ((int) transfer.bytes.getSize() != transfer.size || store.getLaneId (lane) != transfer.laneId)
            return false;
        const auto parent = transfer.file.getParentDirectory();
        if (parent.createDirectory().failed()) return false;
        if (transfer.file.replaceWithData (transfer.bytes.getData(), transfer.bytes.getSize()))
        {
            const int row = store.getNumFiles (lane);
            if (store.addFiles (lane, { transfer.file.getFullPathName() }) == 1)
            {
                if (const auto* entry = store.getEntry (lane, row); entry != nullptr && ! entry->missing)
                    return true; // The project references this persistent local copy.
                store.removeFile (lane, row);
            }
        }
        transfer.file.deleteFile();
        parent.deleteFile();
        return false;
    }

    struct DroppedAudio
    {
        DroppedAudio (int i, int id, int count, juce::File target)
            : lane (i), laneId (id), size (count), file (std::move (target)) {}
        int lane, laneId, size;
        juce::File file;
        juce::MemoryBlock bytes;
    };
    std::optional<DroppedAudio> drop;
    double previewHeartbeat = 0;
    ShooterAudioProcessor& processor;
    shooter::PlaylistStore& store;
    static constexpr std::array<const char*, 3> parameters {
        ShooterAudioProcessor::gainId, ShooterAudioProcessor::rateId, ShooterAudioProcessor::holdRepeatId
    };
    std::array<bool, 3> gestures {};
    juce::var lastGlobals;
    LocalBrowser browser;
    std::unique_ptr<juce::FileChooser> chooser;
};

class WebProcessor final : public ShooterAudioProcessor
{
public:
    juce::AudioProcessorEditor* createEditor() override
    {
        if (Browser::areOptionsSupported (browserOptions())) return new WebEditor (*this);
        return ShooterAudioProcessor::createEditor();
    }
};
}

juce::AudioProcessor* createShooterWithWebEditor()
{
    return new WebProcessor();
}
