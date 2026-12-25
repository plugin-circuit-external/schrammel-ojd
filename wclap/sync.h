/*
    What the editor (ui.wasm) and the engine (module.wasm) exchange beside parameters and states. Both hold a complete
    OJDAudioProcessor, but the editor's never plays.

        file       both           a file of the user's folder (presets, settings), see wclap_juce/file_sync.h. To the module when it
                                  is new or has changed; back when a page opens, or when another instance's page has saved it
        preset     both           u8: changed since it was loaded, then the preset's name. Back once, when a page opens
        size       UI -> module   Size: of the editor, which is part of the state
        opened     module -> UI   everything a page needs at its start was sent. u8: files last, the host gives the plugin a folder
*/

#pragma once

#include "OJDProcessor.h"

#include <wclap_juce/file_sync.h>
#include <wclap_juce/protocol.h>

namespace ojd_sync
{
enum Frame : uint8_t
{
    kFile = juce::webclap::protocol::firstPluginType,
    kPreset,
    kSize,
    kOpened
};

//==============================================================================
// StateAndPresetManager doesn't hand out the name of its preset. Naming a private member is allowed in an explicit
// instantiation, and the friend function below brings it out.
template <typename Tag, auto member>
struct Reveal
{
    friend auto reveal (Tag) { return member; }
};

struct NameTag { friend auto reveal (NameTag); };
struct ModifiedTag { friend auto reveal (ModifiedTag); };
template struct Reveal<NameTag, &jb::StateAndPresetManager::currentPresetName>;
template struct Reveal<ModifiedTag, &jb::StateAndPresetManager::currentPresetWasModified>;

struct Preset
{
    juce::String name; // with *** in front if modified
    bool modified = false;

    static Preset of (OJDAudioProcessor& p)
    {
        return { p.stateAndPresetManager.*reveal (NameTag()), p.stateAndPresetManager.*reveal (ModifiedTag()) };
    }

    void applyTo (OJDAudioProcessor& p) const
    {
        p.stateAndPresetManager.*reveal (NameTag()) = name;
        p.stateAndPresetManager.*reveal (ModifiedTag()) = modified;
    }

    juce::MemoryBlock write() const
    {
        juce::MemoryOutputStream out;
        out.writeByte (modified ? 1 : 0);
        out.write (name.toRawUTF8(), name.getNumBytesAsUTF8());
        return out.getMemoryBlock();
    }

    static bool read (const void* data, size_t size, Preset& preset)
    {
        if (size < 1)
            return false;
        const auto* text = static_cast<const char*> (data);
        preset = { juce::String::fromUTF8 (text + 1, (int) size - 1), text[0] != 0 };
        return true;
    }

    bool operator== (const Preset&) const = default;
};

//==============================================================================
struct Size
{
    int32_t width, height;

    /** Where the original's editor keeps it. */
    void applyTo (OJDAudioProcessor& p) const
    {
        auto ui = p.parameters.state.getChildWithName ("uiState");
        ui.setProperty ("width", (int) width, nullptr);
        ui.setProperty ("height", (int) height, nullptr);
    }
};

//==============================================================================
/** The original never deletes a file, but SettingsManager first creates an empty one, which FileSync would take for a deletion. */
inline bool hasContents (const void* data, size_t size)
{
    juce::webclap::protocol::Reader reader (data, size);
    const auto length = reader.get<uint32_t>();
    return reader.ok && reader.has ((size_t) length + 1);
}

/** The original reads its folder only when a plugin is created, and then tells all others what is new there. */
inline void rescanPresets (OJDAudioProcessor& p)
{
    jb::StateAndPresetManager { p, p.parameters, {}, p.undoManager };
}
} // namespace ojd_sync
