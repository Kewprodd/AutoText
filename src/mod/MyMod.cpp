#include "mod/MyMod.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

#include <pl/Input.hpp>
#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>

namespace clange_me {
namespace {

constexpr const char *kModule = "autotext";
constexpr const char *kButton = "autotext.send";
constexpr const char *kDefaultKey = "X";

std::mutex gMutex;
std::string gCommand = "/help";
std::string gKey     = kDefaultKey;
std::filesystem::path gSettings;
std::atomic<unsigned> gToast{0};
std::atomic<bool> gEnabled{true};

// Android key code of a letter (KEYCODE_A = 29), or 0 if the value is not a letter.
int keyCodeOf(const std::string &key) {
    if (key.size() != 1) return 0;
    const char c = key[0];
    if (c >= 'a' && c <= 'z') return 29 + (c - 'a');
    if (c >= 'A' && c <= 'Z') return 29 + (c - 'A');
    return 0;
}

void loadSettings() {
    std::ifstream in(gSettings);
    std::string command, key;
    if (std::getline(in, command)) gCommand = command;
    if (std::getline(in, key) && !key.empty()) gKey = key;
}

void saveSettings() {
    std::ofstream out(gSettings, std::ios::trunc);
    out << gCommand << '\n' << gKey << '\n';
}

// Shows a short message on the game screen for 3 seconds.
void showToast(const std::string &text) {
    pl::modmenu::DrawCommand cmd{};
    cmd.type  = pl::modmenu::DrawCommandType::Text;
    cmd.x     = 60.0f;
    cmd.y     = 120.0f;
    cmd.size  = 36.0f;
    cmd.color = 0xFFFFFFFF;
    cmd.text  = text;

    const unsigned id = ++gToast;
    pl::modmenu::submitDrawCommands(kModule, {&cmd, 1});
    std::thread([id] {
        std::this_thread::sleep_for(std::chrono::seconds(3));
        if (id == gToast.load()) pl::modmenu::submitDrawCommands(kModule, {});
    }).detach();
}

// Test build: only reports that the bind works. Sending is not implemented yet.
void trigger(const char *source) {
    std::string command;
    {
        std::lock_guard lock(gMutex);
        command = gCommand;
    }
    ClangeMeMod::instance().getSelf().getLogger().info("Triggered by {}: {}", source, command);
    showToast(std::string("AutoText [") + source + "]: " + command);
}

} // namespace

ClangeMeMod &ClangeMeMod::instance() {
    static ClangeMeMod instance;
    return instance;
}

ClangeMeMod::ClangeMeMod() : mSelf(*ll::mod::NativeMod::current()) {}

bool ClangeMeMod::load() {
    auto &self = getSelf();
    std::error_code ec;
    std::filesystem::create_directories(self.getDataDir(), ec);
    if (ec) {
        self.getLogger().error("Failed to create data directory: {}", ec.message());
        return false;
    }
    gSettings = self.getDataDir() / "autotext.txt";
    loadSettings();
    return true;
}

bool ClangeMeMod::enable() {
    auto &self = getSelf();
    gEnabled = true;

    // Key callbacks cannot be removed in this SDK version, so register only once.
    static std::once_flag once;
    std::call_once(once, [] {
        pl::input::registerKeyCallback([](const pl::input::KeyEvent &event) {
            if (!gEnabled || event.keyCode == 0) return false;
            {
                std::lock_guard lock(gMutex);
                if (event.keyCode != keyCodeOf(gKey)) return false;
            }
            if (event.isKeyDown) trigger("bind");
            return true;
        });
    });

    const bool moduleOk =
        pl::modmenu::ModuleBuilder(kModule, "AutoText")
            .description("Sends a saved command on key press (test build)")
            .modId(self.getId())
            .defaultEnabled(true)
            .config("command", "Command", pl::modmenu::ConfigType::Text, gCommand)
            .config("key", "Bind (one letter)", pl::modmenu::ConfigType::Text, gKey)
            .onConfigChanged([](std::string_view, std::string_view key, std::string_view value) {
                std::lock_guard lock(gMutex);
                if (key == "command") gCommand = value;
                if (key == "key") gKey = value;
                saveSettings();
            })
            .onToggle([](std::string_view, bool enabled) { gEnabled = enabled; })
            .registerModule();

    const bool buttonOk =
        pl::modmenu::ButtonBuilder(kButton, "AutoText")
            .moduleId(kModule)
            .modId(self.getId())
            .label("AT")
            .behavior(pl::modmenu::ButtonBehavior::Click)
            .onEvent([](std::string_view, pl::modmenu::ButtonEvent event, float) {
                if (event == pl::modmenu::ButtonEvent::Click) trigger("button");
            })
            .registerButton();

    self.getLogger().info("AutoText registered: module={}, button={}", moduleOk, buttonOk);
    return moduleOk;
}

bool ClangeMeMod::disable() {
    gEnabled = false;
    pl::modmenu::unregisterButton(kButton);
    pl::modmenu::unregisterModule(kModule);
    return true;
}

bool ClangeMeMod::unload() { return true; }

} // namespace clange_me
