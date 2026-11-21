#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

namespace shooter
{
struct PresetInfo
{
    juce::String collection;
    juce::String name;
    juce::File file;
};

/** On-disk preset library, independent of the host's preset browser.

    One file per kit under the app data directory:
      <appData>/ShooterKit/Presets/<Collection>/<Name>.shkpreset

    Files are versioned XML, validated before load, and written atomically via
    a temporary file. Saving never replaces an existing file unless `overwrite`
    is explicitly true; the default creates a numbered copy. None of this code
    runs on the audio thread.
*/
class PresetLibrary
{
public:
    static constexpr int formatVersion = 1;
    static constexpr juce::int64 maxFileBytes = 8 * 1024 * 1024;

    PresetLibrary();
    explicit PresetLibrary (const juce::File& rootDirectory);

    juce::File getRootDirectory() const { return root; }
    void setRootDirectory (const juce::File& newRoot);

    /** Scans collections (sub-folders) and returns presets sorted by collection
        then name. Root-level files appear under "Unfiled". */
    juce::Array<PresetInfo> scan() const;

    /** Writes `preset` (root SHOOTERKIT_PRESET) atomically.

        When `overwrite` is false and the target exists, a numbered copy is made
        instead. Returns the saved file path in the result's message. */
    juce::Result save (const juce::String& collection, const juce::String& name,
                       const juce::ValueTree& preset, bool overwrite = false,
                       juce::File* savedFile = nullptr);

    /** Parses and validates a preset file. On failure `preset` is untouched. */
    juce::Result load (const juce::File& file, juce::ValueTree& preset) const;

    static juce::String sanitiseName (const juce::String& name);
    static bool validate (const juce::ValueTree& preset, juce::String& error);

private:
    juce::File root;
};

} // namespace shooter
