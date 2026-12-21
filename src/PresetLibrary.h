#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

namespace shooter
{
/** One preset file found in the on-disk library.

    `id` is the only handle the web editor ever sends back. It names a file
    inside the library root and is re-validated natively on every operation,
    so no browser-provided path can escape the library.
*/
struct PresetInfo
{
    juce::String collection;
    juce::String name;
    juce::File file;
    juce::String id;
    juce::String collectionId;
    bool isRootLevel = false;
    bool favorite = false;
    bool valid = true;
    juce::StringArray tags;
    juce::String author;
    juce::String description;
    juce::Time modified;
};

/** A real one-level folder, or the synthetic root-level "Unfiled" collection. */
struct PresetCollection
{
    juce::String id;
    juce::String name;
    bool isRoot = false;
    int presetCount = 0;
};

enum class PresetError
{
    none,
    invalidId,
    notFound,
    invalidName,
    reservedName,
    collision,
    invalidPreset,
    tooLarge,
    io,
    outsideLibrary
};

/** Typed native result for library edits. The web bridge maps `errorCode()`
    to a stable string the UI can branch on without parsing messages. */
struct PresetResult
{
    bool ok = false;
    PresetError error = PresetError::none;
    juce::String message;
    juce::String id;
    juce::String name;
    juce::String collectionId;
    juce::String collection;

    juce::String errorCode() const;

    static PresetResult success (juce::String id = {}, juce::String name = {},
                                 juce::String collectionId = {}, juce::String collection = {});
    static PresetResult failure (PresetError error, juce::String message = {});
};

/** Editable metadata stored beside the kit inside the preset XML. */
struct PresetMetadata
{
    juce::StringArray tags;
    bool favorite = false;
    juce::String author;
    juce::String description;
};

/** On-disk preset library, independent of the host's preset browser.

    One file per kit under the app data directory:
      <appData>/ShooterKit/Presets/<Collection>/<Name>.shkpreset
    Root-level files are the legacy "Unfiled" collection.

    Files are versioned XML, validated before load, and written atomically via
    a temporary file. The 0.3.12 API (`save`/`load`/`scan`) remains valid and
    old files without a METADATA child load unchanged. None of this code runs
    on the audio thread.
*/
class PresetLibrary
{
public:
    static constexpr int formatVersion = 1;
    static constexpr int metadataVersion = 1;
    static constexpr int maxTags = 8;
    static constexpr int maxTagLength = 24;
    static constexpr int maxAuthorLength = 64;
    static constexpr int maxDescriptionLength = 400;
    static constexpr int maxNameLength = 64;
    static constexpr juce::int64 maxFileBytes = 8 * 1024 * 1024;

    PresetLibrary();
    explicit PresetLibrary (const juce::File& rootDirectory);

    juce::File getRootDirectory() const { return root; }
    void setRootDirectory (const juce::File& newRoot);

    /** Scans root-level files ("Unfiled") and one folder level, sorted by
        collection then name. Metadata is read defensively: a corrupt file is
        still listed with `valid == false` but never loaded. */
    juce::Array<PresetInfo> scan() const;

    /** Lists the synthetic root collection plus every real folder, including
        empty ones. Symlinked folders are ignored. */
    juce::Array<PresetCollection> listCollections() const;

    /** Writes `preset` (root SHOOTERKIT_PRESET) atomically.

        When `overwrite` is false and the target exists, a numbered copy is made
        instead. Returns the saved file path in the result's message. */
    juce::Result save (const juce::String& collection, const juce::String& name,
                       const juce::ValueTree& preset, bool overwrite = false,
                       juce::File* savedFile = nullptr);

    /** Parses and validates a preset file. On failure `preset` is untouched. */
    juce::Result load (const juce::File& file, juce::ValueTree& preset) const;

    /** Explicit Save As. Unlike the legacy helper this never invents a numbered
        copy: a collision is returned to the caller unless `overwrite` is true. */
    PresetResult saveAs (const juce::String& collectionId, const juce::String& name,
                         const juce::ValueTree& preset, bool overwrite,
                         PresetInfo* saved = nullptr);

    /** Copies a preset, preserving kit and metadata. The new name is
        deterministic: "Name Copy", then "Name Copy 2", etc. */
    PresetResult duplicate (const juce::String& presetId,
                            const juce::String& targetCollectionId = {},
                            PresetInfo* saved = nullptr);

    PresetResult rename (const juce::String& presetId, const juce::String& newName,
                         PresetInfo* saved = nullptr);

    PresetResult move (const juce::String& presetId, const juce::String& targetCollectionId,
                       PresetInfo* saved = nullptr);

    /** Atomically rewrites only the METADATA child. The kit tree is preserved
        byte-for-byte in its serialised form. */
    PresetResult updateMetadata (const juce::String& presetId, const PresetMetadata& metadata,
                                 PresetInfo* saved = nullptr);

    PresetResult createCollection (const juce::String& name, PresetCollection* saved = nullptr);
    PresetResult renameCollection (const juce::String& collectionId, const juce::String& newName,
                                   PresetCollection* saved = nullptr);

    PresetResult find (const juce::String& presetId, PresetInfo& info) const;
    PresetResult findCollection (const juce::String& collectionId, PresetCollection& info) const;

    juce::String idForFile (const juce::File& file) const;

    static juce::String sanitiseName (const juce::String& name);
    static juce::Result validateName (const juce::String& name, juce::String& normalised);
    static bool validate (const juce::ValueTree& preset, juce::String& error);

    static PresetMetadata readMetadata (const juce::ValueTree& preset);
    static juce::Result validateMetadata (const PresetMetadata& metadata, juce::String& error);
    static juce::String normaliseTag (const juce::String& tag);
    static bool isReservedName (const juce::String& name);

private:
    juce::Result resolvePresetId (const juce::String& id, juce::File& file,
                                  juce::String& collectionId, juce::String& collection,
                                  bool mustExist) const;
    juce::Result resolveCollectionId (const juce::String& id, juce::File& folder,
                                      juce::String& collection, bool mustExist) const;
    juce::String rootCollectionLabel() const;
    juce::String collectionLabelForFolder (const juce::String& folderName) const;
    PresetInfo infoForFile (const juce::File& file, const juce::String& collectionId,
                            const juce::String& collection) const;
    juce::Result writePresetFile (const juce::File& target, const juce::ValueTree& preset) const;

    juce::File root;
};

} // namespace shooter
