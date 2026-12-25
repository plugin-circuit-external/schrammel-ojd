/*
    Schrammel OJD's editor as ui.wasm.

    The original editor runs on the original's processor, which never processes audio here. The kit's bridge carries the
    parameters. Presets are files, see sync.h for how they, the preset's name and the editor's size get to the module and back.

    The exports at the end are called from webclap-ui.js.
*/

#include <emscripten.h>

#include <wclap_juce/editor.h>
#include <wclap_juce/editor_bridge.h>

#include "OJDAudioProcessorEditor.h"
#include "WebFonts.h"
#include "sync.h"

#include <algorithm>
#include <map>

EM_JS (void, wclap_js_send, (const void* data, int size), {
    const host = Module["webclapHost"];
    if (host && host.send) host.send (HEAPU8.slice (data, data + size));
});

namespace
{
using namespace ojd_sync;

struct App
{
    std::unique_ptr<juce::ScopedJuceInitialiser_GUI> juce;
    std::unique_ptr<OJDAudioProcessor> processor;
    std::unique_ptr<juce::webclap::ProcessorBridge> bridge;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    wclap_juce::FileSync files { jb::StateAndPresetManager::presetDirectory };
    Preset preset; // what the module has
    std::map<juce::uint32, float> values; // the same, while the bridge settles
    juce::uint32 settleUntil = 0;
    bool opened = false, filesLast = false, filesReceived = false, nameReceived = false, sizeChanged = false;
    bool welcomeSkipped = false, settingsKnown = false;
    int lastWidth = 0, lastHeight = 0;
    double pixelRatio = 1.0, startTime = -1.0;
};

App* app = nullptr;

void sendToHost (const void* data, size_t size) { wclap_js_send (data, (int) size); }

const juce::File& getSettingsFile()
{
    static const auto file = jb::StateAndPresetManager::presetDirectory.getChildFile ("Settings.json");
    return file;
}

/** The original welcomes the user once per computer. Where nothing remembers that it would be every time, so not at all. This
    file is not for the module, and goes if the host does give the plugin a folder. */
void skipWelcome()
{
    // Longer than the one the original writes, so that FileSync never takes that for this one
    getSettingsFile().replaceWithText ("{\"LastMOTDVersionDisplayed\":0}" + juce::String::repeatedString (" ", 100));
    app->files.setShipped();
    app->welcomeSkipped = true;
}

void createEditor()
{
    if (app->filesLast && app->welcomeSkipped && ! app->settingsKnown)
    {
        getSettingsFile().deleteFile();
        app->welcomeSkipped = false;
    }

    rescanPresets (*app->processor);
    app->filesReceived = app->nameReceived = false;

    app->editor.reset (app->processor->createEditorIfNeeded());
    app->editor->setTopLeftPosition (0, 0);
    app->lastWidth = app->editor->getWidth();
    app->lastHeight = app->editor->getHeight();
    juce::webclap::setDesktop (app->lastWidth, app->lastHeight, app->pixelRatio);

    app->editor->addToDesktop (0);
    app->editor->setVisible (true);
    app->bridge->sendResize (app->lastWidth, app->lastHeight);
}

void followSize()
{
    const auto width = app->editor->getWidth(), height = app->editor->getHeight();

    if (width != app->lastWidth || height != app->lastHeight)
    {
        app->lastWidth = width;
        app->lastHeight = height;
        app->sizeChanged = true;
        app->bridge->sendResize (width, height);
    }

    if (app->sizeChanged && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        app->sizeChanged = false;
        const Size size { width, height };
        size.applyTo (*app->processor); // the editor keeps it in the state it was created with, not in one loaded later
        app->bridge->sendPluginFrame (kSize, &size, sizeof (size));
    }
}

/** The menu follows a state the host has loaded, and what a late module says. */
void showPresetName()
{
    for (auto* child : app->editor->getChildren())
        if (auto* component = dynamic_cast<jb::PresetManagerComponent*> (child))
            if (auto* menu = dynamic_cast<juce::ComboBox*> (&component->getPresetMenu()))
                menu->setText (Preset::of (*app->processor).name, juce::dontSendNotification);
}

/** After the bridge's flush: the module marks a preset as modified when a parameter changes, so its name has to come later. */
void sendPreset()
{
    const auto preset = Preset::of (*app->processor);

    if (preset != app->preset)
    {
        app->preset = preset;
        const auto frame = preset.write();
        app->bridge->sendPluginFrame (kPreset, frame.getData(), frame.getSize());
    }
}

void sendFiles()
{
    // It writes its file when it is deleted, and reads it again when it is needed. A page may never get to delete it
    if (app->filesLast && ! app->welcomeSkipped && ! app->settingsKnown)
        if (auto* settings = jb::SettingsManager::getInstanceWithoutCreating())
            if (settings->settingExists ("LastMOTDVersionDisplayed"))
            {
                jb::SettingsManager::deleteInstance();
                app->settingsKnown = true;
            }

    app->files.sendChanges ([] (const auto& frame)
    {
        if (hasContents (frame.data(), frame.size()))
            app->bridge->sendPluginFrame (kFile, frame.data(), frame.size());
    }, 4 << 20);
}

//==============================================================================
void rememberValues()
{
    for (auto* parameter : app->processor->getParameters())
        app->values[juce::webclap::clapIdFor (*parameter)] = parameter->getValue();
}

/** After a state from the host, the bridge takes what changes outside of a gesture for a part of that state and doesn't send it.
    Here it is the user: another preset or an undo. The whole state tells the module. */
void sendWhileSettling()
{
    if (app->settleUntil == 0 || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        return;

    if ((juce::int32) (juce::Time::getMillisecondCounter() - app->settleUntil) > 0)
    {
        app->settleUntil = 0;
        return;
    }

    const auto& parameters = app->processor->getParameters();
    if (std::none_of (parameters.begin(), parameters.end(), [] (auto* parameter)
        { return std::abs (app->values[juce::webclap::clapIdFor (*parameter)] - parameter->getValue()) > 1.0e-5f; }))
        return;

    rememberValues();
    juce::MemoryBlock state;
    static_cast<juce::AudioProcessor&> (*app->processor).getStateInformation (state);
    juce::webclap::protocol::Writer w (juce::webclap::protocol::state);
    w.put (state.getData(), state.getSize());
    sendToHost (w.bytes.data(), w.bytes.size());
}

void receiveState()
{
    app->preset = Preset::of (*app->processor);
    app->nameReceived = true;
    app->settleUntil = juce::jmax (1u, juce::Time::getMillisecondCounter() + 300); // the bridge's settleMilliseconds
    rememberValues();
}

void receiveFrame (juce::uint8 type, const juce::uint8* payload, size_t size)
{
    if (type == kFile)
    {
        if (! hasContents (payload, size))
            return;

        const auto path = app->files.receive (payload, size);
        app->filesReceived |= path.isNotEmpty();
        app->settingsKnown |= path == getSettingsFile().getFileName();
    }
    else if (type == kPreset)
    {
        // The module may answer late. What the user has chosen meanwhile is newer
        if (Preset preset; Preset::read (payload, size, preset) && Preset::of (*app->processor) == app->preset)
        {
            preset.applyTo (*app->processor);
            app->preset = preset;
            app->nameReceived = true;
        }
    }
    else if (type == kOpened && size == 1)
    {
        app->filesLast = payload[0] != 0;
        app->opened = true;
    }
}
} // namespace

extern "C"
{
EMSCRIPTEN_KEEPALIVE void wclap_ui_set_screen (int width, int height)
{
    juce::webclap::setScreenSize (width, height);
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_init (double pixelRatio)
{
    if (app != nullptr)
        return 1;

    app = new App();
    app->pixelRatio = pixelRatio;

    juce::webclap::registerFont (WebFonts::DejaVuSans_ttf, (size_t) WebFonts::DejaVuSans_ttfSize, true);
    juce::webclap::registerFont (WebFonts::DejaVuSansBold_ttf, (size_t) WebFonts::DejaVuSansBold_ttfSize);
    juce::webclap::setDesktop (16, 16, pixelRatio);

    app->juce = std::make_unique<juce::ScopedJuceInitialiser_GUI>();
    app->processor = std::make_unique<OJDAudioProcessor>();
    app->bridge = std::make_unique<juce::webclap::ProcessorBridge> (*app->processor, sendToHost);
    app->bridge->onPluginFrame = receiveFrame;
    app->bridge->onRemoteState = receiveState;
    app->bridge->onRemoteValue = [] (juce::uint32 id, double)
    {
        if (auto* parameter = app->bridge->findParameter (id))
            app->values[id] = parameter->getValue();
    };
    skipWelcome();
    app->bridge->sendHello();
    return 1;
}

/** Returns the number of dirty rectangles to copy to the canvas. */
EMSCRIPTEN_KEEPALIVE int wclap_ui_frame (double timeMs)
{
    if (app == nullptr)
        return 0;

    if (app->startTime < 0)
        app->startTime = timeMs;

    // Without an answer from the module after a second, it shows the defaults
    if (app->editor == nullptr
        && ((app->opened && app->bridge->getSnapshotsReceived() > 0) || timeMs - app->startTime > 1000.0))
        createEditor();

    if (app->editor != nullptr && std::exchange (app->filesReceived, false))
        rescanPresets (*app->processor);

    if (app->editor != nullptr && std::exchange (app->nameReceived, false))
        showPresetName();

    const auto changed = juce::webclap::tick (timeMs);

    if (app->editor != nullptr)
        followSize();

    sendWhileSettling();
    app->bridge->flush();

    // Not before everything the module has is here
    if (app->editor != nullptr && app->opened)
    {
        sendPreset();
        sendFiles();
    }

    return changed ? (int) juce::webclap::getDirtyRects().size() : 0;
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_set_desktop (int width, int height, double pixelRatio)
{
    if (app != nullptr)
        app->pixelRatio = pixelRatio;

    juce::webclap::setDesktop (width, height, pixelRatio);
}

EMSCRIPTEN_KEEPALIVE const uint8_t* wclap_ui_framebuffer() { return juce::webclap::getFramebuffer(); }
EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_width()      { return juce::webclap::getFramebufferWidth(); }
EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_height()     { return juce::webclap::getFramebufferHeight(); }

/** x, y, width, height per rectangle, physical pixels. */
EMSCRIPTEN_KEEPALIVE const int* wclap_ui_dirty_rects()
{
    return reinterpret_cast<const int*> (juce::webclap::getDirtyRects().data());
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_mouse (int type, float x, float y, int buttons, int modifiers)
{
    juce::webclap::mouse ((juce::webclap::MouseEventType) type, x, y, buttons, modifiers);
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_wheel (float x, float y, float deltaX, float deltaY, int isSmooth, int modifiers)
{
    return juce::webclap::wheel (x, y, deltaX, deltaY, isSmooth != 0, modifiers) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_key (int isDown, int keyCode, int textCharacter, int modifiers)
{
    return juce::webclap::key (isDown != 0, keyCode, (juce::juce_wchar) textCharacter, modifiers) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_focus (int hasFocus) { juce::webclap::focus (hasFocus != 0); }

EMSCRIPTEN_KEEPALIVE void wclap_ui_clipboard (const char* utf8)
{
    juce::webclap::setClipboardText (juce::String::fromUTF8 (utf8));
}

/** A protocol frame from the DSP side (relayed by the host). */
EMSCRIPTEN_KEEPALIVE void wclap_ui_receive (const uint8_t* data, int size)
{
    if (app != nullptr)
        app->bridge->receive (data, (size_t) size);
}

/** Parameter list as JSON, for test hosts that have no DSP module to ask. Not part of the protocol. */
EMSCRIPTEN_KEEPALIVE const char* wclap_ui_describe()
{
    static std::string json;

    if (app == nullptr)
        return "[]";

    juce::Array<juce::var> list;

    for (auto* parameter : app->processor->getParameters())
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("id", (juce::int64) juce::webclap::ProcessorBridge::clapIdFor (*parameter));
        object->setProperty ("name", parameter->getName (64));
        object->setProperty ("value", parameter->getValue());
        object->setProperty ("text", parameter->getCurrentValueAsText());
        list.add (juce::var (object));
    }

    json = juce::JSON::toString (juce::var (list), true).toStdString();
    return json.c_str();
}

/** Display text for a normalised value, for the same test hosts. */
EMSCRIPTEN_KEEPALIVE const char* wclap_ui_value_text (uint32_t clapId, double value)
{
    static std::string text;

    if (app == nullptr)
        return "";

    if (auto* parameter = app->bridge->findParameter (clapId))
        text = parameter->getText ((float) value, 32).toStdString();
    else
        text.clear();

    return text.c_str();
}
}
