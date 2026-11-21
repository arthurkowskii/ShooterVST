#include "PresetLibrary.h"

#include <cmath>

namespace shooter
{
namespace
{
constexpr const char* presetRootType = "SHOOTERKIT_PRESET";
constexpr const char* presetExtension = ".shkpreset";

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
} // namespace

PresetLibrary::PresetLibrary() : root (defaultRoot()) {}

PresetLibrary::PresetLibrary (const juce::File& rootDirectory) : root (rootDirectory) {}

void PresetLibrary::setRootDirectory (const juce::File& newRoot)
{
    root = newRoot;
}

juce::String PresetLibrary::sanitiseName (const juce::String& name)
{
    auto cleaned = name.trim();

    if (cleaned.isEmpty())
        cleaned = "Preset";

    // Keep the name readable but safe on Windows, macOS and Linux.
    cleaned = cleaned.retainCharacters ("abcdefghijklmnopqrstuvwxyz"
                                        "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                        "0123456789 -_()");

    while (cleaned.contains ("  "))
        cleaned = cleaned.replace ("  ", " ");

    cleaned = cleaned.trimCharactersAtStart (" .");
    cleaned = cleaned.trimCharactersAtEnd (" .");

    if (cleaned.isEmpty())
        cleaned = "Preset";

    return cleaned.substring (0, 64);
}

juce::Array<PresetInfo> PresetLibrary::scan() const
{
    juce::Array<PresetInfo> results;

    if (! root.isDirectory())
        return results;

    auto scanFolder = [&results] (const juce::File& folder, const juce::String& collection)
    {
        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findFiles))
        {
            const auto file = entry.getFile();

            if (file.getFileExtension().toLowerCase() != presetExtension)
                continue;

            results.add ({ collection, file.getFileNameWithoutExtension(), file });
        }
    };

    scanFolder (root, "Unfiled");

    for (const auto& entry : juce::RangedDirectoryIterator (root, false, "*", juce::File::findDirectories))
        scanFolder (entry.getFile(), entry.getFile().getFileName());

    std::sort (results.begin(), results.end(), [] (const PresetInfo& a, const PresetInfo& b)
    {
        if (a.collection != b.collection)
            return a.collection < b.collection;

        return a.name < b.name;
    });

    return results;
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

                    for (int p = 0; p < 6; ++p)
                        if (! finiteProperty (child, juce::Identifier ("p" + juce::String (p)), 0.0))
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
        for (int suffix = 2; suffix < 1000; ++suffix)
        {
            auto candidate = folder.getChildFile (baseName + " " + juce::String (suffix) + presetExtension);

            if (! candidate.existsAsFile())
            {
                target = candidate;
                break;
            }
        }
    }

    auto copy = preset.createCopy();
    copy.setProperty ("name", target.getFileNameWithoutExtension(), nullptr);
    copy.setProperty ("collection", collectionName, nullptr);

    auto xml = copy.createXml();

    if (xml == nullptr)
        return juce::Result::fail ("Cannot serialise preset");

    const auto text = xml->toString();

    if ((juce::int64) text.getNumBytesAsUTF8() > maxFileBytes)
        return juce::Result::fail ("Preset is larger than the size limit");

    // Atomic replace: write a sibling temporary file, then move it over.
    juce::TemporaryFile temporary (target);

    if (! temporary.getFile().replaceWithText (text, false, false, "\n"))
        return juce::Result::fail ("Cannot write preset file");

    if (! temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Cannot finalise preset file");

    if (savedFile != nullptr)
        *savedFile = target;

    return juce::Result::ok();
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

} // namespace shooter
