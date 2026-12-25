/*
    Schrammel OJD as module.wasm: the original's processor, wrapped by the kit's plugin.cpp. OJD_HEADLESS leaves out the editor,
    which is ui.wasm (editor.cpp). sync.h lists what the two exchange beside parameters and states.
*/

#include "sync.h"

#include <wclap_juce/plugin.h>

#include <clap/plugin-features.h>

#include <map>
#include <optional>
#include <vector>

namespace
{
using namespace ojd_sync;

struct Page;

/** What the pages have saved: for all instances, as long as the module is loaded, or in the folder the host gives the plugin. */
struct Shared
{
    wclap_juce::FileSync files { jb::StateAndPresetManager::presetDirectory };
    std::vector<Page*> pages;
};

Shared& getShared()
{
    static Shared shared;
    return shared;
}

/** Runs on the main thread, while the audio thread may be processing. */
struct Page final : wclap_juce::PageExtension
{
    Page() { getShared().pages.push_back (this); }
    ~Page() override { std::erase (getShared().pages, this); }

    void receive (juce::AudioProcessor& processor, std::uint8_t type, const void* payload, std::size_t size) override
    {
        auto& p = static_cast<OJDAudioProcessor&> (processor);

        if (type == kFile)
        {
            if (! hasContents (payload, size))
                return;

            const auto path = getShared().files.receive (payload, size);
            if (path.isEmpty())
                return;

            rescanPresets (p); // or a state with this preset's name would write the file again
            for (auto* page : getShared().pages)
                if (page != this)
                    page->changed[path] = juce::MemoryBlock (payload, size);
        }
        else if (type == kPreset)
        {
            if (Preset preset; Preset::read (payload, size, preset) && preset != Preset::of (p))
            {
                preset.applyTo (p);
                pageEditedState = true;
            }
        }
        else if (Size s {}; type == kSize && size == sizeof (s))
        {
            std::memcpy (&s, payload, sizeof (s));
            s.applyTo (p);
            pageEditedState = true;
        }
    }

    void opened() override
    {
        opening.emplace (getShared().files);
        opening->forget();
        changed.clear(); // it gets everything
    }

    void update (juce::AudioProcessor& processor, const Sender& send) override
    {
        if (opening)
        {
            if (! opening->sendChanges ([&] (const auto& frame) { send (kFile, frame.data(), frame.size()); }, 1 << 20))
                return;

            opening.reset();
            const auto preset = Preset::of (static_cast<OJDAudioProcessor&> (processor)).write();
            send (kPreset, preset.getData(), preset.getSize());
            const std::uint8_t filesLast = jb::StateAndPresetManager::presetDirectory.createDirectory().wasOk() ? 1 : 0;
            send (kOpened, &filesLast, 1);
        }

        for (const auto& [path, frame] : std::exchange (changed, {}))
            send (kFile, frame.getData(), frame.getSize());
    }

private:
    std::optional<wclap_juce::FileSync> opening;        // what a page that has just opened still has to get
    std::map<juce::String, juce::MemoryBlock> changed;  // by another instance's page
};
} // namespace

std::unique_ptr<wclap_juce::PageExtension> wclap_juce::createPageExtension() { return std::make_unique<Page>(); }

const wclap_juce::PluginInfo& wclap_juce::getPluginInfo()
{
    static const char* const features[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_DISTORTION, nullptr };

    static const PluginInfo info {
        "io.schrammel.ojd", // the original's AAX identifier, it has no CLAP
        JucePlugin_Name,
        JucePlugin_Manufacturer,
        "https://schrammel.io",
        JucePlugin_VersionString,
        "Model of a modern classic guitar overdrive pedal",
        features,
        "/ui/index.html",
        310, // OJDEditorConstants
        588
    };

    return info;
}
