// Macro Assist for Geometry Dash 2.2091 (Geode).
//
// Load a macro (a list of your clicks for a level) from the pause menu. While you
// play, your jump clicks are realigned to the macro's timing, and optionally the
// macro fills in clicks you miss. See Assist.hpp for the timing model.

#include <Geode/Geode.hpp>
#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CCMenuItemSpriteExtra.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/PauseLayer.hpp>
#include <Geode/binding/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>

#include <cstdint>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

#include "Assist.hpp"
#include "MacroFile.hpp"

using namespace geode::prelude;

namespace {

// All of this runs on the game's main thread (file picker results are delivered
// there by async::TaskHolder).
struct Runtime {
    macroassist::Assist assist;
    std::vector<macroassist::MacroEvent> recording;
    std::string macroName;
    std::string levelName;
    bool seeded = false;   // assist has been seeked for the current run of the level
    double lastNow = 0.0;  // game clock at the previous frame
    bool injecting = false; // true while the mod itself delivers a jump to the game
};

Runtime& macroState() {
    static Runtime instance;
    return instance;
}

struct Settings {
    bool enabled = true;
    bool autoFire = true;
    bool record = false;
    int64_t windowMs = 120;
};

Settings readSettings() {
    auto* mod = Mod::get();
    Settings settings;
    settings.enabled = mod->getSettingValue<bool>("enabled");
    settings.autoFire = mod->getSettingValue<bool>("auto-fire");
    settings.record = mod->getSettingValue<bool>("record");
    settings.windowMs = mod->getSettingValue<int64_t>("window-ms");
    return settings;
}

void applySettings(Settings const& settings) {
    auto& rt = macroState();
    rt.assist.setWindow(static_cast<double>(settings.windowMs) / 1000.0);
    rt.assist.setAutoFire(settings.autoFire);
}

bool isPlayLayer(GJBaseGameLayer* layer) {
    return layer != nullptr && geode::cast::typeinfo_cast<PlayLayer*>(layer) != nullptr;
}

bool isPausedPlayLayer(GJBaseGameLayer* layer) {
    auto* playLayer = geode::cast::typeinfo_cast<PlayLayer*>(layer);
    return playLayer != nullptr && playLayer->m_isPaused;
}

void notifyOk(std::string const& text) {
    Notification::create(text, NotificationIcon::Success)->show();
}

void notifyError(std::string const& text) {
    Notification::create(text, NotificationIcon::Error)->show();
}

// Delivers a jump press/release to the game through the normal input path. The
// hook below sees `injecting` and forwards it without treating it as a player click.
void injectJump(GJBaseGameLayer* layer, bool down) {
    auto& rt = macroState();
    rt.injecting = true;
    layer->handleButton(down, 1, true);
    rt.injecting = false;
}

// Called once per game frame, before the game advances its physics.
void runAssistFrame(GJBaseGameLayer* layer, float dt) {
    auto& rt = macroState();
    double now = layer->m_gameState.m_levelTime;

    if (!rt.seeded || now + 1e-6 < rt.lastNow) {
        // The level (re)started, or a checkpoint was loaded: the game clock jumped back.
        rt.assist.seek(now);
        auto& recording = rt.recording;
        while (!recording.empty() && recording.back().time >= now) {
            recording.pop_back();
        }
        rt.seeded = true;
    }
    rt.lastNow = now;

    if (isPausedPlayLayer(layer)) {
        return;
    }
    auto settings = readSettings();
    if (!settings.enabled || !rt.assist.hasMacro()) {
        return;
    }
    applySettings(settings);

    // Macro events due before the next frame are delivered at the start of this one.
    for (bool down : rt.assist.collectDue(now, now + 0.5 * static_cast<double>(dt))) {
        injectJump(layer, down);
    }
}

std::string sanitizeFileName(std::string name) {
    if (name.empty()) {
        return "level";
    }
    for (auto& c : name) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok) {
            c = '_';
        }
    }
    return name;
}

void saveRecording() {
    auto& rt = macroState();
    if (rt.recording.empty()) {
        return;
    }

    auto dir = Mod::get()->getSaveDir() / "macros";
    auto made = file::createDirectoryAll(dir);
    if (made.isErr()) {
        notifyError(fmt::format("Could not create the macros folder: {}", made.unwrapErr()));
        return;
    }

    auto fileName = sanitizeFileName(rt.levelName) + "-" + std::to_string(std::time(nullptr)) + ".txt";
    auto path = dir / fileName;
    auto text = macroassist::serializeMacro(
        rt.recording, "Macro Assist recording of '" + rt.levelName + "'"
    );
    auto written = file::writeString(path, text);
    if (written.isErr()) {
        notifyError(fmt::format("Could not save the macro: {}", written.unwrapErr()));
    }
    else {
        notifyOk(fmt::format("Macro saved to macros/{}", fileName));
    }
    rt.recording.clear();
}

void loadMacroFile(asp::fs::Path const& path) {
    auto text = file::readString(path);
    if (text.isErr()) {
        notifyError(fmt::format("Could not read the file: {}", text.unwrapErr()));
        return;
    }

    auto parsed = macroassist::parseMacro(std::move(text).unwrap());
    if (!parsed.ok) {
        notifyError("Invalid macro: " + parsed.error);
        return;
    }

    std::string full = path.string();
    auto slash = full.find_last_of("/\\");
    std::string name = slash == std::string::npos ? full : full.substr(slash + 1);

    auto& rt = macroState();
    auto clicks = parsed.events.size();
    rt.assist.setMacro(std::move(parsed.events));
    rt.macroName = name;
    rt.seeded = false; // re-seek on the next frame
    notifyOk(fmt::format("Loaded {} clicks from {}", clicks, name));
}

void pickMacroFile() {
    static async::TaskHolder<file::PickResult> holder;

    file::FilePickOptions options;
    file::FilePickOptions::Filter filter;
    filter.description = "Macro files";
    filter.files = {"*.txt", "*.macro"};
    options.filters.push_back(filter);

    holder.spawn(
        file::pick(file::PickMode::OpenFile, options),
        [](file::PickResult result) {
            if (result.isErr()) {
                notifyError(fmt::format("Could not open the file picker: {}", result.unwrapErr()));
                return;
            }
            auto picked = std::move(result).unwrap();
            if (picked.has_value()) {
                loadMacroFile(*picked);
            }
        }
    );
}

void clearMacro() {
    auto& rt = macroState();
    rt.assist.clear();
    rt.macroName.clear();
    notifyOk("Macro cleared");
}

void showMacroPopup() {
    auto& rt = macroState();
    auto settings = readSettings();

    std::string status = rt.assist.hasMacro()
        ? fmt::format("Macro loaded: {} clicks from {}", rt.assist.size(), rt.macroName)
        : std::string("No macro loaded.");
    status += fmt::format(
        "\nAssist: {} | Click window: {} ms | Auto-fire: {} | Record: {}",
        settings.enabled ? "on" : "off",
        settings.windowMs,
        settings.autoFire ? "on" : "off",
        settings.record ? "on" : "off"
    );

    createQuickPopup(
        "Macro Assist", status, "Clear", "Load",
        [](auto, bool load) {
            if (load) {
                pickMacroFile();
            }
            else {
                clearMacro();
            }
        }
    );
}

} // namespace

// Hooks on the base layer so both update and input run before the game handles them.
// Every hook checks that the layer is really a PlayLayer, since the editor shares this class.
class $modify(MacroGameLayer, GJBaseGameLayer) {
    void update(float dt) {
        if (isPlayLayer(this)) {
            runAssistFrame(this, dt);
        }
        GJBaseGameLayer::update(dt);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        bool jump = button == 1 && isPlayer1;
        if (jump && isPlayLayer(this) && !isPausedPlayLayer(this)) {
            auto& rt = macroState();
            auto settings = readSettings();

            if (!rt.injecting && settings.enabled && rt.seeded && rt.assist.hasMacro()) {
                applySettings(settings);
                auto verdict = rt.assist.onPlayerInput(down, this->m_gameState.m_levelTime);
                if (verdict == macroassist::InputVerdict::Swallow) {
                    return;
                }
            }

            if (settings.record) {
                rt.recording.push_back(macroassist::MacroEvent{this->m_gameState.m_levelTime, down});
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

class $modify(MacroPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) {
            return false;
        }
        // Macros belong to one level, so starting a level drops the previous macro.
        auto& rt = macroState();
        rt.assist.clear();
        rt.recording.clear();
        rt.macroName.clear();
        rt.levelName = level ? level->m_levelName : std::string();
        rt.seeded = false;
        rt.lastNow = 0.0;
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        // A retry starts a new attempt, so the recording starts over. The macro stays.
        auto& rt = macroState();
        rt.recording.clear();
        rt.seeded = false;
    }

    void levelComplete() {
        PlayLayer::levelComplete();
        saveRecording();
    }
};

class $modify(MacroPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (PlayLayer::get() == nullptr) {
            return;
        }

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto sprite = ButtonSprite::create("Macro", 0.7f);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(MacroPauseLayer::onMacroButton));
        auto menu = CCMenu::create();
        menu->addChild(button);
        menu->setPosition(CCPoint(winSize.width - 60.f, 40.f));
        this->addChild(menu, 100);
    }

    void onMacroButton(CCObject*) {
        showMacroPopup();
    }
};
