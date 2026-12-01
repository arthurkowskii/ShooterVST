#include "PresetLibrary.h"
#include "Dsp.h"

#include <algorithm>
#include <cmath>

namespace shooter
{
namespace
{
constexpr const char* presetRootType = "SHOOTERKIT_PRESET";
constexpr const char* presetExtension = ".shkpreset";
constexpr const char* metadataNode = "METADATA";
constexpr const char* tagNode = "TAG";

juce::File defaultRoot()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("ShooterKit")
        .getChildFile ("Presets");
}

bool finiteProperty (const juce::ValueTree& tree, const juce::Identifier& name, double fallback)
{
    const auto value = (double) tree.getProperty (name, fallback);
    return std::isfinite (value);
}

/** Latin-1 and common Latin Extended letters are accepted in names and tags.
    The codepoints are written as numbers so the source file stays ASCII and
    the set is identical when MSVC compiles without /utf-8. */
const juce::String& accentLetters()
{
    static const juce::String letters = []
    {
        static const juce::juce_wchar points[] = {
            0x00e0, 0x00e1, 0x00e2, 0x00e3, 0x00e4, 0x00e5, 0x00e6, 0x00e7,
            0x00e8, 0x00e9, 0x00ea, 0x00eb, 0x00ec, 0x00ed, 0x00ee, 0x00ef,
            0x00f0, 0x00f1, 0x00f2, 0x00f3, 0x00f4, 0x00f5, 0x00f6, 0x00f8,
            0x00f9, 0x00fa, 0x00fb, 0x00fc, 0x00fd, 0x00fe, 0x00ff,
            0x00c0, 0x00c1, 0x00c2, 0x00c3, 0x00c4, 0x00c5, 0x00c6, 0x00c7,
            0x00c8, 0x00c9, 0x00ca, 0x00cb, 0x00cc, 0x00cd, 0x00ce, 0x00cf,
            0x00d0, 0x00d1, 0x00d2, 0x00d3, 0x00d4, 0x00d5, 0x00d6, 0x00d8,
            0x00d9, 0x00da, 0x00db, 0x00dc, 0x00dd, 0x00de, 0x0178,
            0x0153, 0x0152, 0x0161, 0x0160, 0x017e, 0x017d
        };

        juce::String result;
        for (auto c : points)
            result += c;

        return result;
    }();

    return letters;
}

bool isAllowedNameChar (juce::juce_wchar c)
{
    return juce::CharacterFunctions::isLetterOrDigit (c)
        || accentLetters().containsChar (c)
        || c == ' ' || c == '-' || c == '_' || c == '(' || c == ')'
        || c == '\'' || c == '&' || c == ',';
}

bool isAllowedTagChar (juce::juce_wchar c)
{
    return juce::CharacterFunctions::isLetterOrDigit (c)
        || accentLetters().containsChar (c)
        || c == ' ' || c == '-' || c == '_' || c == '&' || c == '\'';
}

juce::String collapseSpaces (juce::String text)
{
    while (text.contains ("  "))
        text = text.replace ("  ", " ");
    return text.trim();
}

/** A single filesystem component read from an ID. This intentionally does not
    enforce our "new name" character policy: legacy files with unusual but legal
    names must still be addressable. Path separators and dot components are
    always rejected, which makes traversal impossible even before existence or
    symlink checks. */
bool isSingleComponent (const juce::String& name)
{
    return name.isNotEmpty()
        && name.length() <= 255
        && name != "." && name != ".."
        && ! name.containsChar ('/')
        && ! name.containsChar ('\\')
        && ! name.containsChar (0);
}

bool hasControlChars (const juce::String& text)
{
    for (auto c : text)
        if (c < 32 && c != '\n' && c != '\r' && c != '\t')
            return true;
    return false;
}

juce::String withSuffixWithinLimit (juce::String base, const juce::String& suffix)
{
    const auto max = (size_t) PresetLibrary::maxNameLength;

    if (base.length() + suffix.length() > (int) max)
        base = base.substring (0, (int) max - suffix.length());

    return base + suffix;
}

juce::ValueTree metadataTree (const PresetMetadata& metadata)
{
    juce::ValueTree meta (metadataNode);
    meta.setProperty ("version", PresetLibrary::metadataVersion, nullptr);

    if (metadata.favorite)
        meta.setProperty ("favorite", true, nullptr);

    if (metadata.author.isNotEmpty())
        meta.setProperty ("author", metadata.author, nullptr);

    if (metadata.description.isNotEmpty())
        meta.setProperty ("description", metadata.description, nullptr);

    for (const auto& tag : metadata.tags)
    {
        juce::ValueTree child (tagNode);
        child.setProperty ("value", tag, nullptr);
        meta.addChild (child, -1, nullptr);
    }

    return meta;
}
} // namespace

juce::String PresetResult::errorCode() const
{
    switch (error)
    {
        case PresetError::none:          return "ok";
        case PresetError::invalidId:     return "invalid-id";
        case PresetError::notFound:      return "not-found";
        case PresetError::invalidName:   return "invalid-name";
        case PresetError::reservedName:  return "reserved-name";
        case PresetError::collision:     return "collision";
        case PresetError::invalidPreset: return "invalid-preset";
        case PresetError::tooLarge:      return "too-large";
        case PresetError::io:            return "io";
        case PresetError::outsideLibrary:return "outside-library";
    }

    return "io";
}

PresetResult PresetResult::success (juce::String id, juce::String name,
                                    juce::String collectionId, juce::String collection)
{
    PresetResult result;
    result.ok = true;
    result.id = std::move (id);
    result.name = std::move (name);
    result.collectionId = std::move (collectionId);
    result.collection = std::move (collection);
    return result;
}

PresetResult PresetResult::failure (PresetError error, juce::String message)
{
    PresetResult result;
    result.ok = false;
    result.error = error;
    result.message = std::move (message);
    return result;
}

PresetLibrary::PresetLibrary() : root (defaultRoot()) {}

PresetLibrary::PresetLibrary (const juce::File& rootDirectory) : root (rootDirectory) {}

void PresetLibrary::setRootDirectory (const juce::File& newRoot)
{
    root = newRoot;
}

bool PresetLibrary::isReservedName (const juce::String& name)
{
    const auto base = name.trim().upToFirstOccurrenceOf (".", false, false).trim().toUpperCase();

    if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL"
        || base == "CONIN$" || base == "CONOUT$")
        return true;

    if (base.startsWith ("COM") || base.startsWith ("LPT"))
    {
        const auto number = base.substring (3);
        return number.length() == 1 && number[0] >= '1' && number[0] <= '9';
    }

    return false;
}

juce::String PresetLibrary::sanitiseName (const juce::String& name)
{
    auto trimmed = name.trim();

    if (trimmed.isEmpty())
        return "Preset";

    juce::String cleaned;

    for (auto c : trimmed)
        if (isAllowedNameChar (c))
            cleaned += c;

    cleaned = collapseSpaces (cleaned);
    cleaned = cleaned.trimCharactersAtStart (" .");
    cleaned = cleaned.trimCharactersAtEnd (" .");

    if (cleaned.isEmpty())
        cleaned = "Preset";

    if (isReservedName (cleaned))
        cleaned += "_";

    return cleaned.substring (0, maxNameLength);
}

juce::Result PresetLibrary::validateName (const juce::String& name, juce::String& normalised)
{
    const auto trimmed = name.trim();

    if (trimmed.isEmpty())
        return juce::Result::fail ("Name is required");

    if (trimmed != name)
        return juce::Result::fail ("Name cannot start or end with spaces");

    if (trimmed.length() > maxNameLength)
        return juce::Result::fail ("Name must be " + juce::String (maxNameLength)
                                   + " characters or fewer");

    if (isReservedName (trimmed))
        return juce::Result::fail ("That name is reserved on Windows");

    if (trimmed == "." || trimmed == "..")
        return juce::Result::fail ("That name is not allowed");

    if (sanitiseName (trimmed) != trimmed)
        return juce::Result::fail ("Name contains unsupported characters; use letters, digits, spaces, - _ ( ) ' & ,");

    normalised = trimmed;
    return juce::Result::ok();
}

juce::String PresetLibrary::normaliseTag (const juce::String& tag)
{
    juce::String cleaned;

    for (auto c : tag.trim())
    {
        if (c == '\n' || c == '\r' || c == '\t')
            c = ' ';

        if (isAllowedTagChar (c))
            cleaned += c;
        else
            return {};
    }

    cleaned = collapseSpaces (cleaned);

    if (cleaned.length() > maxTagLength)
        return {};

    return cleaned;
}

juce::Result PresetLibrary::validateMetadata (const PresetMetadata& metadata, juce::String& error)
{
    if (metadata.tags.size() > maxTags)
    {
        error = "A preset can have at most " + juce::String (maxTags) + " tags";
        return juce::Result::fail (error);
    }

    juce::StringArray seen;

    for (const auto& raw : metadata.tags)
    {
        if (raw.trim().isEmpty())
            continue;

        const auto tag = normaliseTag (raw);

        if (tag.isEmpty())
        {
            error = "Tags may only contain letters, digits, spaces, - _ & '";
            return juce::Result::fail (error);
        }

        if (! seen.contains (tag, true))
            seen.add (tag);
    }

    if (seen.size() > maxTags)
    {
        error = "A preset can have at most " + juce::String (maxTags) + " tags";
        return juce::Result::fail (error);
    }

    if (metadata.author.length() > maxAuthorLength)
    {
        error = "Author must be " + juce::String (maxAuthorLength) + " characters or fewer";
        return juce::Result::fail (error);
    }

    if (metadata.description.length() > maxDescriptionLength)
    {
        error = "Description must be " + juce::String (maxDescriptionLength) + " characters or fewer";
        return juce::Result::fail (error);
    }

    if (hasControlChars (metadata.author) || hasControlChars (metadata.description))
    {
        error = "Author and description cannot contain control characters";
        return juce::Result::fail (error);
    }

    return juce::Result::ok();
}

PresetMetadata PresetLibrary::readMetadata (const juce::ValueTree& preset)
{
    PresetMetadata metadata;
    const auto meta = preset.getChildWithName (metadataNode);

    if (! meta.isValid())
        return metadata;

    const auto version = (int) meta.getProperty ("version", metadataVersion);

    if (version < 1 || version > metadataVersion)
        return metadata;

    metadata.favorite = (bool) meta.getProperty ("favorite", false);
    metadata.author = meta.getProperty ("author", "").toString().trim().substring (0, maxAuthorLength);
    metadata.description = meta.getProperty ("description", "").toString().trim()
                               .substring (0, maxDescriptionLength);

    for (const auto& child : meta)
    {
        if (! child.hasType (tagNode))
            continue;

        const auto tag = normaliseTag (child.getProperty ("value", "").toString());

        if (tag.isEmpty())
            continue;

        if (! metadata.tags.contains (tag, true))
            metadata.tags.add (tag);

        if (metadata.tags.size() >= maxTags)
            break;
    }

    return metadata;
}

juce::String PresetLibrary::rootCollectionLabel() const
{
    const auto realUnfiled = root.getChildFile ("Unfiled");

    if (realUnfiled.isDirectory() && ! realUnfiled.isSymbolicLink())
        return "Unfiled (root)";

    return "Unfiled";
}

juce::String PresetLibrary::collectionLabelForFolder (const juce::String& folderName) const
{
    return folderName;
}

juce::String PresetLibrary::idForFile (const juce::File& file) const
{
    const auto parent = file.getParentDirectory();

    if (parent == root)
        return "root:" + file.getFileName();

    if (parent.getParentDirectory() == root)
        return "folder:" + parent.getFileName() + "/" + file.getFileName();

    return {};
}

PresetInfo PresetLibrary::infoForFile (const juce::File& file, const juce::String& collectionId,
                                       const juce::String& collection) const
{
    PresetInfo info;
    info.collection = collection;
    info.name = file.getFileNameWithoutExtension();
    info.file = file;
    info.id = idForFile (file);
    info.collectionId = collectionId;
    info.isRootLevel = collectionId == "root";
    info.modified = file.getLastModificationTime();
    info.valid = false;

    const auto size = file.getSize();

    if (size <= 0 || size > maxFileBytes)
        return info;

    auto xml = juce::parseXML (file);

    if (xml == nullptr)
        return info;

    auto tree = juce::ValueTree::fromXml (*xml);
    juce::String error;

    if (! validate (tree, error))
        return info;

    info.valid = true;
    const auto metadata = readMetadata (tree);
    info.tags = metadata.tags;
    info.favorite = metadata.favorite;
    info.author = metadata.author;
    info.description = metadata.description;

    return info;
}

juce::Array<PresetInfo> PresetLibrary::scan() const
{
    juce::Array<PresetInfo> results;

    if (! root.isDirectory())
        return results;

    const auto rootLabel = rootCollectionLabel();

    auto scanFolder = [this, &results] (const juce::File& folder, const juce::String& collectionId,
                                        const juce::String& collection)
    {
        if (folder.isSymbolicLink())
            return;

        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findFiles))
        {
            const auto file = entry.getFile();

            if (file.isSymbolicLink())
                continue;

            if (file.getFileExtension().toLowerCase() != presetExtension)
                continue;

            if (file.getFileNameWithoutExtension().isEmpty())
                continue;

            results.add (infoForFile (file, collectionId, collection));
        }
    };

    scanFolder (root, "root", rootLabel);

    for (const auto& entry : juce::RangedDirectoryIterator (root, false, "*", juce::File::findDirectories))
    {
        const auto folder = entry.getFile();

        if (folder.isSymbolicLink())
            continue;

        scanFolder (folder, "folder:" + folder.getFileName(),
                    collectionLabelForFolder (folder.getFileName()));
    }

    std::sort (results.begin(), results.end(), [] (const PresetInfo& a, const PresetInfo& b)
    {
        const auto collectionOrder = a.collection.compareIgnoreCase (b.collection);

        if (collectionOrder != 0)
            return collectionOrder < 0;

        return a.name.compareIgnoreCase (b.name) < 0;
    });

    return results;
}

juce::Array<PresetCollection> PresetLibrary::listCollections() const
{
    juce::Array<PresetCollection> results;

    auto countPresets = [] (const juce::File& folder)
    {
        int count = 0;

        if (! folder.isDirectory() || folder.isSymbolicLink())
            return count;

        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findFiles))
        {
            const auto file = entry.getFile();

            if (! file.isSymbolicLink()
                && file.getFileExtension().toLowerCase() == presetExtension
                && file.getFileNameWithoutExtension().isNotEmpty())
                ++count;
        }

        return count;
    };

    results.add ({ "root", rootCollectionLabel(), true, countPresets (root) });

    juce::Array<PresetCollection> folders;

    if (root.isDirectory())
    {
        for (const auto& entry : juce::RangedDirectoryIterator (root, false, "*", juce::File::findDirectories))
        {
            const auto folder = entry.getFile();

            if (folder.isSymbolicLink())
                continue;

            folders.add ({ "folder:" + folder.getFileName(),
                           collectionLabelForFolder (folder.getFileName()),
                           false,
                           countPresets (folder) });
        }
    }

    std::sort (folders.begin(), folders.end(), [] (const PresetCollection& a, const PresetCollection& b)
    {
        return a.name.compareIgnoreCase (b.name) < 0;
    });

    results.addArray (folders);
    return results;
}

juce::Result PresetLibrary::resolvePresetId (const juce::String& id, juce::File& file,
                                             juce::String& collectionId, juce::String& collection,
                                             bool mustExist) const
{
    if (id.isEmpty() || id.length() > 1024)
        return juce::Result::fail ("Invalid preset id");

    if (id.startsWith ("root:"))
    {
        const auto fileName = id.substring (5);

        if (! isSingleComponent (fileName)
            || fileName.toLowerCase().endsWith (presetExtension) == false
            || juce::File (fileName).getFileNameWithoutExtension().isEmpty())
            return juce::Result::fail ("Invalid preset id");

        file = root.getChildFile (fileName);

        if (file.getParentDirectory() != root || file.isSymbolicLink())
            return juce::Result::fail ("Preset path is outside the library");

        collectionId = "root";
        collection = rootCollectionLabel();

        if (mustExist && ! file.existsAsFile())
            return juce::Result::fail ("Preset file not found");

        return juce::Result::ok();
    }

    if (id.startsWith ("folder:"))
    {
        const auto rest = id.substring (7);
        const auto slash = rest.indexOfChar ('/');

        if (slash <= 0 || slash >= rest.length() - 1)
            return juce::Result::fail ("Invalid preset id");

        const auto folderName = rest.substring (0, slash);
        const auto fileName = rest.substring (slash + 1);

        if (! isSingleComponent (folderName)
            || ! isSingleComponent (fileName)
            || ! fileName.toLowerCase().endsWith (presetExtension)
            || juce::File (fileName).getFileNameWithoutExtension().isEmpty())
            return juce::Result::fail ("Invalid preset id");

        const auto folder = root.getChildFile (folderName);

        if (folder.getParentDirectory() != root || folder.isSymbolicLink())
            return juce::Result::fail ("Preset path is outside the library");

        file = folder.getChildFile (fileName);

        if (file.getParentDirectory() != folder || file.isSymbolicLink())
            return juce::Result::fail ("Preset path is outside the library");

        collectionId = "folder:" + folderName;
        collection = collectionLabelForFolder (folderName);

        if (mustExist)
        {
            if (! folder.isDirectory() || ! file.existsAsFile())
                return juce::Result::fail ("Preset file not found");
        }

        return juce::Result::ok();
    }

    return juce::Result::fail ("Invalid preset id");
}

juce::Result PresetLibrary::resolveCollectionId (const juce::String& id, juce::File& folder,
                                                 juce::String& collection, bool mustExist) const
{
    if (id == "root")
    {
        folder = root;
        collection = rootCollectionLabel();
        return juce::Result::ok();
    }

    if (id.startsWith ("folder:"))
    {
        const auto name = id.substring (7);

        if (! isSingleComponent (name))
            return juce::Result::fail ("Invalid collection id");

        folder = root.getChildFile (name);

        if (folder.getParentDirectory() != root || folder.isSymbolicLink())
            return juce::Result::fail ("Collection path is outside the library");

        collection = collectionLabelForFolder (name);

        if (mustExist && ! folder.isDirectory())
            return juce::Result::fail ("Collection not found");

        return juce::Result::ok();
    }

    return juce::Result::fail ("Invalid collection id");
}

juce::Result PresetLibrary::writePresetFile (const juce::File& target,
                                             const juce::ValueTree& preset) const
{
    juce::String error;

    if (! validate (preset, error))
        return juce::Result::fail (error);

    auto xml = preset.createXml();

    if (xml == nullptr)
        return juce::Result::fail ("Cannot serialise preset");

    const auto text = xml->toString();

    if ((juce::int64) text.getNumBytesAsUTF8() > maxFileBytes)
        return juce::Result::fail ("Preset is larger than the size limit");

    if (target.isSymbolicLink())
        return juce::Result::fail ("Refusing to write through a symbolic link");

    const auto parent = target.getParentDirectory();

    if (! parent.isDirectory() && ! parent.createDirectory().wasOk())
        return juce::Result::fail ("Cannot create preset folder");

    if (target.exists() && ! target.existsAsFile())
        return juce::Result::fail ("A folder already uses this preset name");

    // Atomic replace: write a sibling temporary file, then move it over.
    juce::TemporaryFile temporary (target);

    if (! temporary.getFile().replaceWithText (text, false, false, "\n"))
        return juce::Result::fail ("Cannot write preset file");

    if (! temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Cannot finalise preset file");

    return juce::Result::ok();
}

juce::Result PresetLibrary::save (const juce::String& collection, const juce::String& name,
                                  const juce::ValueTree& preset, bool overwrite,
                                  juce::File* savedFile)
{
    juce::String error;

    if (! validate (preset, error))
        return juce::Result::fail (error);

    const auto collectionName = sanitiseName (collection.isEmpty() ? juce::String ("User") : collection);
    const auto baseName = sanitiseName (name);
    const auto folder = root.getChildFile (collectionName);

    if (! folder.createDirectory().wasOk())
        return juce::Result::fail ("Cannot create preset folder: " + folder.getFullPathName());

    auto target = folder.getChildFile (baseName + presetExtension);

    if (target.existsAsFile() && ! overwrite)
    {
        // Non-destructive default: save a numbered copy instead of replacing.
        bool found = false;

        for (int suffix = 2; suffix < 1000; ++suffix)
        {
            auto candidate = folder.getChildFile (baseName + " " + juce::String (suffix)
                                                  + presetExtension);

            if (! candidate.existsAsFile())
            {
                target = candidate;
                found = true;
                break;
            }
        }

        if (! found)
            return juce::Result::fail ("Cannot find a free copy name");
    }

    auto copy = preset.createCopy();
    copy.setProperty ("name", target.getFileNameWithoutExtension(), nullptr);
    copy.setProperty ("collection", collectionName, nullptr);

    const auto written = writePresetFile (target, copy);

    if (written.failed())
        return written;

    if (savedFile != nullptr)
        *savedFile = target;

    return juce::Result::ok();
}

PresetResult PresetLibrary::saveAs (const juce::String& collectionId, const juce::String& name,
                                    const juce::ValueTree& preset, bool overwrite,
                                    PresetInfo* saved)
{
    juce::String presetError;

    if (! validate (preset, presetError))
        return PresetResult::failure (PresetError::invalidPreset, presetError);

    juce::File folder;
    juce::String collection;

    const auto resolved = resolveCollectionId (collectionId, folder, collection, false);

    if (resolved.failed())
        return PresetResult::failure (PresetError::invalidId, resolved.getErrorMessage());

    juce::String normalised;
    const auto nameResult = validateName (name, normalised);

    if (nameResult.failed())
    {
        const auto reserved = isReservedName (name.trim());
        return PresetResult::failure (reserved ? PresetError::reservedName : PresetError::invalidName,
                                      nameResult.getErrorMessage());
    }

    if (! folder.createDirectory().wasOk())
        return PresetResult::failure (PresetError::io, "Cannot create preset folder");

    const auto target = folder.getChildFile (normalised + presetExtension);

    if (target.isSymbolicLink())
        return PresetResult::failure (PresetError::outsideLibrary,
                                      "Refusing to write through a symbolic link");

    if (target.exists() && ! overwrite)
        return PresetResult::failure (PresetError::collision,
                                      "A preset named \"" + normalised + "\" already exists in "
                                      + collection);

    auto copy = preset.createCopy();
    copy.setProperty ("name", normalised, nullptr);
    copy.setProperty ("collection", collectionId == "root" ? "Unfiled" : folder.getFileName(),
                      nullptr);

    const auto written = writePresetFile (target, copy);

    if (written.failed())
        return PresetResult::failure (PresetError::io, written.getErrorMessage());

    const auto id = idForFile (target);

    if (saved != nullptr)
    {
        PresetInfo info;
        const auto found = find (id, info);

        if (found.ok)
            *saved = info;
    }

    return PresetResult::success (id, normalised, collectionId, collection);
}

PresetResult PresetLibrary::find (const juce::String& presetId, PresetInfo& info) const
{
    juce::File file;
    juce::String collectionId, collection;

    const auto resolved = resolvePresetId (presetId, file, collectionId, collection, true);

    if (resolved.failed())
        return PresetResult::failure (PresetError::notFound, resolved.getErrorMessage());

    info = infoForFile (file, collectionId, collection);

    return PresetResult::success (info.id, info.name, info.collectionId, info.collection);
}

PresetResult PresetLibrary::findCollection (const juce::String& collectionId,
                                            PresetCollection& info) const
{
    juce::File folder;
    juce::String collection;

    const auto resolved = resolveCollectionId (collectionId, folder, collection, true);

    if (resolved.failed())
        return PresetResult::failure (PresetError::notFound, resolved.getErrorMessage());

    int count = 0;

    for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findFiles))
    {
        const auto file = entry.getFile();

        if (! file.isSymbolicLink()
            && file.getFileExtension().toLowerCase() == presetExtension
            && file.getFileNameWithoutExtension().isNotEmpty())
            ++count;
    }

    info = { collectionId, collection, collectionId == "root", count };
    return PresetResult::success (info.id, info.name, info.id, info.name);
}

PresetResult PresetLibrary::duplicate (const juce::String& presetId,
                                       const juce::String& targetCollectionId,
                                       PresetInfo* saved)
{
    PresetInfo source;

    const auto found = find (presetId, source);

    if (found.ok == false)
        return PresetResult::failure (PresetError::notFound, "Preset not found");

    if (! source.valid)
        return PresetResult::failure (PresetError::invalidPreset,
                                      "This preset file is not readable and cannot be duplicated");

    juce::File folder = source.file.getParentDirectory();
    juce::String collectionId = source.collectionId;
    juce::String collection = source.collection;

    if (targetCollectionId.isNotEmpty())
    {
        const auto resolved = resolveCollectionId (targetCollectionId, folder, collection, true);

        if (resolved.failed())
            return PresetResult::failure (PresetError::invalidId, resolved.getErrorMessage());

        collectionId = targetCollectionId;
    }

    const auto base = sanitiseName (source.name);
    juce::File target;
    juce::String candidate;
    bool free = false;

    for (int suffix = 1; suffix < 1000; ++suffix)
    {
        const auto extra = suffix == 1 ? juce::String (" Copy")
                                       : " Copy " + juce::String (suffix);
        candidate = withSuffixWithinLimit (base, extra);
        target = folder.getChildFile (candidate + presetExtension);

        if (target.isSymbolicLink())
            return PresetResult::failure (PresetError::outsideLibrary,
                                          "Refusing to write through a symbolic link");

        if (! target.exists())
        {
            free = true;
            break;
        }
    }

    if (! free)
        return PresetResult::failure (PresetError::collision,
                                      "Cannot find a free copy name after 999 attempts");

    juce::ValueTree tree;

    const auto loaded = load (source.file, tree);

    if (loaded.failed())
        return PresetResult::failure (PresetError::invalidPreset, loaded.getErrorMessage());

    tree.setProperty ("name", candidate, nullptr);
    tree.setProperty ("collection", collectionId == "root" ? "Unfiled" : folder.getFileName(),
                      nullptr);

    const auto written = writePresetFile (target, tree);

    if (written.failed())
        return PresetResult::failure (PresetError::io, written.getErrorMessage());

    const auto id = idForFile (target);

    if (saved != nullptr)
    {
        PresetInfo info;
        const auto result = find (id, info);

        if (result.ok)
            *saved = info;
    }

    return PresetResult::success (id, candidate, collectionId, collection);
}

PresetResult PresetLibrary::rename (const juce::String& presetId, const juce::String& newName,
                                    PresetInfo* saved)
{
    PresetInfo source;

    const auto found = find (presetId, source);

    if (found.ok == false)
        return PresetResult::failure (PresetError::notFound, "Preset not found");

    juce::String normalised;
    const auto nameResult = validateName (newName, normalised);

    if (nameResult.failed())
        return PresetResult::failure (isReservedName (newName.trim()) ? PresetError::reservedName
                                                                      : PresetError::invalidName,
                                      nameResult.getErrorMessage());

    if (normalised == source.name)
        return PresetResult::success (source.id, source.name, source.collectionId, source.collection);

    const auto folder = source.file.getParentDirectory();
    const auto target = folder.getChildFile (normalised + presetExtension);

    if (target.isSymbolicLink())
        return PresetResult::failure (PresetError::outsideLibrary,
                                      "Refusing to write through a symbolic link");

    if (target.exists())
        return PresetResult::failure (PresetError::collision,
                                      "A preset named \"" + normalised + "\" already exists in "
                                      + source.collection);

    juce::ValueTree tree;

    const auto loaded = load (source.file, tree);

    if (loaded.failed())
        return PresetResult::failure (PresetError::invalidPreset, loaded.getErrorMessage());

    tree.setProperty ("name", normalised, nullptr);
    tree.setProperty ("collection", source.isRootLevel ? "Unfiled" : folder.getFileName(), nullptr);

    const auto written = writePresetFile (target, tree);

    if (written.failed())
        return PresetResult::failure (PresetError::io, written.getErrorMessage());

    if (! source.file.deleteFile())
    {
        target.deleteFile();
        return PresetResult::failure (PresetError::io,
                                      "Cannot remove the previous preset file; rename was cancelled");
    }

    const auto id = idForFile (target);

    if (saved != nullptr)
    {
        PresetInfo info;
        const auto result = find (id, info);

        if (result.ok)
            *saved = info;
    }

    return PresetResult::success (id, normalised, source.collectionId, source.collection);
}

PresetResult PresetLibrary::move (const juce::String& presetId,
                                  const juce::String& targetCollectionId,
                                  PresetInfo* saved)
{
    PresetInfo source;

    const auto found = find (presetId, source);

    if (found.ok == false)
        return PresetResult::failure (PresetError::notFound, "Preset not found");

    juce::File folder;
    juce::String collection;

    const auto resolved = resolveCollectionId (targetCollectionId, folder, collection, true);

    if (resolved.failed())
        return PresetResult::failure (PresetError::invalidId, resolved.getErrorMessage());

    if (targetCollectionId == source.collectionId)
        return PresetResult::success (source.id, source.name, source.collectionId, source.collection);

    const auto target = folder.getChildFile (source.file.getFileName());

    if (target.isSymbolicLink())
        return PresetResult::failure (PresetError::outsideLibrary,
                                      "Refusing to write through a symbolic link");

    if (target.exists())
        return PresetResult::failure (PresetError::collision,
                                      "A preset named \"" + source.name + "\" already exists in "
                                      + collection);

    juce::ValueTree tree;

    const auto loaded = load (source.file, tree);

    if (loaded.failed())
        return PresetResult::failure (PresetError::invalidPreset, loaded.getErrorMessage());

    tree.setProperty ("collection", targetCollectionId == "root" ? "Unfiled" : folder.getFileName(),
                      nullptr);

    const auto written = writePresetFile (target, tree);

    if (written.failed())
        return PresetResult::failure (PresetError::io, written.getErrorMessage());

    if (! source.file.deleteFile())
    {
        target.deleteFile();
        return PresetResult::failure (PresetError::io,
                                      "Cannot remove the previous preset file; move was cancelled");
    }

    const auto id = idForFile (target);

    if (saved != nullptr)
    {
        PresetInfo info;
        const auto result = find (id, info);

        if (result.ok)
            *saved = info;
    }

    return PresetResult::success (id, source.name, targetCollectionId, collection);
}

PresetResult PresetLibrary::updateMetadata (const juce::String& presetId,
                                            const PresetMetadata& metadata,
                                            PresetInfo* saved)
{
    PresetInfo source;

    const auto found = find (presetId, source);

    if (found.ok == false)
        return PresetResult::failure (PresetError::notFound, "Preset not found");

    juce::String error;

    if (validateMetadata (metadata, error).failed())
        return PresetResult::failure (PresetError::invalidName, error);

    juce::ValueTree tree;

    const auto loaded = load (source.file, tree);

    if (loaded.failed())
        return PresetResult::failure (PresetError::invalidPreset, loaded.getErrorMessage());

    PresetMetadata normalised = metadata;
    normalised.tags.clear();

    for (const auto& raw : metadata.tags)
    {
        const auto tag = normaliseTag (raw);

        if (tag.isNotEmpty() && ! normalised.tags.contains (tag, true))
            normalised.tags.add (tag);
    }

    // Remove every metadata child, including duplicates from a hand-edited
    // file, before writing the single canonical node.
    for (int i = tree.getNumChildren(); --i >= 0;)
        if (tree.getChild (i).hasType (metadataNode))
            tree.removeChild (i, nullptr);

    const auto replacement = metadataTree (normalised);

    if (replacement.getNumChildren() > 0
        || replacement.hasProperty ("favorite")
        || replacement.hasProperty ("author")
        || replacement.hasProperty ("description"))
        tree.addChild (replacement, -1, nullptr);

    const auto written = writePresetFile (source.file, tree);

    if (written.failed())
        return PresetResult::failure (PresetError::io, written.getErrorMessage());

    if (saved != nullptr)
    {
        PresetInfo info;
        const auto result = find (source.id, info);

        if (result.ok)
            *saved = info;
    }

    return PresetResult::success (source.id, source.name, source.collectionId, source.collection);
}

PresetResult PresetLibrary::createCollection (const juce::String& name, PresetCollection* saved)
{
    juce::String normalised;
    const auto nameResult = validateName (name, normalised);

    if (nameResult.failed())
        return PresetResult::failure (isReservedName (name.trim()) ? PresetError::reservedName
                                                                    : PresetError::invalidName,
                                      nameResult.getErrorMessage());

    const auto folder = root.getChildFile (normalised);

    if (folder.exists() || folder.isSymbolicLink())
        return PresetResult::failure (PresetError::collision,
                                      "A collection named \"" + normalised + "\" already exists");

    if (! folder.createDirectory().wasOk())
        return PresetResult::failure (PresetError::io, "Cannot create the collection folder");

    const PresetCollection info { "folder:" + normalised, normalised, false, 0 };

    if (saved != nullptr)
        *saved = info;

    return PresetResult::success (info.id, info.name, info.id, info.name);
}

PresetResult PresetLibrary::renameCollection (const juce::String& collectionId,
                                              const juce::String& newName,
                                              PresetCollection* saved)
{
    if (collectionId == "root")
        return PresetResult::failure (PresetError::invalidName,
                                      "The Unfiled collection cannot be renamed");

    if (! collectionId.startsWith ("folder:"))
        return PresetResult::failure (PresetError::invalidId, "Invalid collection id");

    juce::File folder;
    juce::String collection;

    const auto resolved = resolveCollectionId (collectionId, folder, collection, true);

    if (resolved.failed())
        return PresetResult::failure (PresetError::notFound, resolved.getErrorMessage());

    juce::String normalised;
    const auto nameResult = validateName (newName, normalised);

    if (nameResult.failed())
        return PresetResult::failure (isReservedName (newName.trim()) ? PresetError::reservedName
                                                                      : PresetError::invalidName,
                                      nameResult.getErrorMessage());

    if (normalised == collection)
        return PresetResult::success (collectionId, collection, collectionId, collection);

    const auto target = root.getChildFile (normalised);

    if (target.exists() || target.isSymbolicLink())
        return PresetResult::failure (PresetError::collision,
                                      "A collection named \"" + normalised + "\" already exists");

    if (! folder.moveFileTo (target))
        return PresetResult::failure (PresetError::io, "Cannot rename the collection folder");

    PresetCollection info { "folder:" + normalised, normalised, false, 0 };
    PresetCollection counted;

    if (findCollection (info.id, counted).ok)
        info = counted;

    if (saved != nullptr)
        *saved = info;

    return PresetResult::success (info.id, info.name, info.id, info.name);
}

juce::Result PresetLibrary::load (const juce::File& file, juce::ValueTree& preset) const
{
    if (! file.existsAsFile())
        return juce::Result::fail ("Preset file not found");

    if (file.getSize() <= 0 || file.getSize() > maxFileBytes)
        return juce::Result::fail ("Preset file is empty or too large");

    auto xml = juce::parseXML (file);

    if (xml == nullptr)
        return juce::Result::fail ("Preset file is not valid XML");

    auto tree = juce::ValueTree::fromXml (*xml);

    juce::String error;

    if (! validate (tree, error))
        return juce::Result::fail (error);

    preset = tree;
    return juce::Result::ok();
}

bool PresetLibrary::validate (const juce::ValueTree& preset, juce::String& error)
{
    if (! preset.isValid() || ! preset.hasType (presetRootType))
    {
        error = "Not a Shooter Kit preset";
        return false;
    }

    const auto version = (int) preset.getProperty ("version", 0);

    if (version < 1 || version > formatVersion)
    {
        error = "Unsupported preset version " + juce::String (version);
        return false;
    }

    const auto parameters = preset.getChildWithName ("PARAMETERS");
    const auto playlists = preset.getChildWithName ("PLAYLISTS");

    if (! parameters.isValid() && ! playlists.isValid())
    {
        error = "Preset contains no kit data";
        return false;
    }

    if (playlists.isValid())
    {
        const auto playlistVersion = (int) playlists.getProperty ("version", 1);

        if (playlistVersion < 1 || playlistVersion > 3)
        {
            error = "Unsupported playlist data version " + juce::String (playlistVersion);
            return false;
        }

        int playlistCount = 0;

        for (const auto& list : playlists)
        {
            if (! list.hasType ("PLAYLIST"))
                continue;

            if (++playlistCount > 16)
            {
                error = "Preset has more than 16 playlists";
                return false;
            }

            if (! finiteProperty (list, "volumeDb", 0.0) || ! finiteProperty (list, "pan", 0.0))
            {
                error = "Preset has a non-finite lane mix value";
                return false;
            }

            const auto offsetMs = (double) list.getProperty ("offsetMs", 0.0);

            if (! std::isfinite (offsetMs) || offsetMs < 0.0 || offsetMs > 3000.0)
            {
                error = "Preset lane offset is outside 0..3000 ms";
                return false;
            }

            int fxCount = 0;

            for (const auto& child : list)
            {
                if (child.hasType ("FILE"))
                {
                    if (child.getProperty ("path").toString().isEmpty())
                    {
                        error = "Preset has an empty sample path";
                        return false;
                    }
                }
                else if (child.hasType ("FXSLOT"))
                {
                    if (++fxCount > 8)
                    {
                        error = "Preset lane has more than 8 effects";
                        return false;
                    }

                    if (child.getProperty ("type").toString().isEmpty())
                    {
                        error = "Preset has an effect without a type";
                        return false;
                    }

                    const auto type = effectTypeFromId (child.getProperty ("type").toString());

                    if (type == EffectType::none)
                    {
                        error = "Preset has an unknown effect type";
                        return false;
                    }

                    const auto model = (int) child.getProperty ("model", 0);

                    if (model < 0 || model > 1)
                    {
                        error = "Preset has an unsupported effect model";
                        return false;
                    }

                    const auto& descriptor = getEffectDescriptorForModel (type, model);

                    for (int p = 0; p < 6; ++p)
                        if (! finiteProperty (child, juce::Identifier ("p" + juce::String (p)), 0.0))
                        {
                            error = "Preset has a non-finite effect parameter";
                            return false;
                        }

                    // Range clamping belongs to PlaylistStore::restoreState(),
                    // which uses this same descriptor. Keeping out-of-range
                    // legacy values valid here avoids rejecting old files; the
                    // store clamps before publishing the chain.
                    for (int p = 0; p < descriptor.numParams; ++p)
                        if (child.hasProperty (juce::Identifier ("p" + juce::String (p)))
                            && ! finiteProperty (child, juce::Identifier ("p" + juce::String (p)),
                                                 (double) descriptor.params[(size_t) p].defaultValue))
                        {
                            error = "Preset has a non-finite effect parameter";
                            return false;
                        }
                }
            }
        }
    }

    return true;
}

} // namespace shooter
