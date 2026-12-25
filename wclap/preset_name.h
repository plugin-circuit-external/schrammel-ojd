/*
    One name for a preset's file, its entry in the menu and the state. CMakeLists.txt puts these calls into PluginBase's preset
    manager, which takes any text: "A/B" became a file in a folder nobody looks into.
*/

#pragma once

#include <juce_core/juce_core.h>

namespace ojd_preset
{
/** Changes nothing about a name that is legal already. Empty stays empty. */
inline juce::String makeLegal (const juce::String& name)
{
    if (name.isEmpty())
        return {};

    // getChildFile() takes a leading ~ for the user's folder
    auto legal = juce::File::createLegalFileName (name).trimCharactersAtStart ("~ \t").trimEnd();
    while (legal.getNumBytesAsUTF8() > 240) // file systems allow 255 with the extension
        legal = legal.dropLastCharacters (1).trimEnd();
    return legal.isEmpty() ? juce::String ("Preset") : legal;
}

/** The same for what the user has typed. A name of nothing but illegal characters doesn't replace another preset. */
inline juce::String fromUser (const juce::String& name, const juce::File& folder)
{
    const auto legal = makeLegal (name);
    if (legal != "Preset" || name.trim() == legal)
        return legal;

    auto unused = legal;
    for (int i = 2; folder.getChildFile (unused + ".xml").exists(); ++i)
        unused = legal + " " + juce::String (i);
    return unused;
}
} // namespace ojd_preset
