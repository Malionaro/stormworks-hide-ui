// hide_ui - "Hide UI without Photo Mode": a key hides the in-game HUD while you keep playing, a second key hides only the elements
// chosen in the settings (clock, notifications, money, status bars, tool bar). For the SWML loader (mod.ini, settings.default.ini,
// the export swml_mod_init) and for swinject (SW_MOD) alike; the work is sw/hud.hpp (REPORT 3.154n, 3.173), the code of qol's hud part.
//
// SWML: the loader calls swml_mod_init(api, mod) after it loaded the DLL; this mod does not use the loader's table (its own hooks come
// from sw/hud.hpp through the runtime, which DllMain started) and returns 1 = running. The settings are read from settings.ini next to
// the DLL (the file the SWML manager writes; settings.default.ini when there is none), again at every key press.
//
// Not hidden: the crosshair and the version text (they are not in the HUD tree). Only the HUD of the game world (not the editors).

#include "sw/hud.hpp"
#include "sw/input.hpp"
#include "sw/mod.hpp"

#include <windows.h>

#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

SW_MOD("hide_ui")

// SWML entry: (const swml_api*, swml_mod*) -> 1 running, 0 unload. Declared here from the loader's documented contract.
extern "C" __declspec(dllexport) int swml_mod_init(const void*, void*) { return 1; }

namespace {

constexpr int kKeyLeftCtrl = 341, kKeyRightCtrl = 345;

std::string folder() {
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(&folder), &self);
    char path[MAX_PATH] = {};
    GetModuleFileNameA(self, path, MAX_PATH);
    std::string s(path);
    const auto slash = s.find_last_of("\\/");
    return slash == std::string::npos ? std::string(".") : s.substr(0, slash);
}

std::string settings_file() {
    const std::string dir = folder();
    const std::string user = dir + "\\settings.ini";
    if (GetFileAttributesA(user.c_str()) != INVALID_FILE_ATTRIBUTES) return user;
    return dir + "\\settings.default.ini";
}

std::string text(const std::string& file, const char* key, const char* fallback) {
    char buf[64] = {};
    GetPrivateProfileStringA("hud", key, fallback, buf, sizeof buf, file.c_str());
    std::string s(buf);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool flag(const std::string& file, const char* key, bool fallback) {
    return GetPrivateProfileIntA("hud", key, fallback ? 1 : 0, file.c_str()) != 0;
}

// a key name of the settings -> GLFW key code (-1 unknown)
int key_code(const std::string& n) {
    if (n.size() >= 2 && n[0] == 'f' && std::isdigit(static_cast<unsigned char>(n[1]))) {
        const int f = std::atoi(n.c_str() + 1);
        if (f >= 1 && f <= 25) return 289 + f;   // GLFW_KEY_F1 = 290
    }
    if (n.size() == 1 && n[0] >= 'a' && n[0] <= 'z') return 'A' + (n[0] - 'a');
    if (n.size() == 1 && n[0] >= '0' && n[0] <= '9') return n[0];
    struct Named {
        const char* name;
        int code;
    };
    static const Named kNamed[] = {{"insert", 260}, {"delete", 261}, {"pageup", 266}, {"pagedown", 267}, {"home", 268}, {"end", 269},
                                   {"scrolllock", 281}, {"pause", 284}, {"backquote", 96}, {"tab", 258}};
    for (const Named& k : kNamed)
        if (n == k.name) return k.code;
    return -1;
}

bool down(int code) {
    std::uint8_t raw = 0;
    return code >= 0 && sw::input::glfw_key_state(code, raw) && raw != 0;
}

// the elements of the HUD tree by class (hud_probe, REPORT 3.173) and the setting that hides each
struct Part {
    const char* key;
    const char* cls;
};
const Part kParts[] = {
    {"clock", "c_ui_element_time_date_panel"},
    {"notifications", "c_ui_element_notification_system"},
    {"minimap_icon", "c_ui_element_minimap_notification_panel"},
    {"money", "currency_display::c_ui_element_hud_interface"},
    {"status_bars", "c_ui_element_hud_stats"},
    {"tool_bar", "c_ui_element_inventory_bar"},
};

std::vector<sw::hud::Rule> rules_of(const std::string& file) {
    std::vector<sw::hud::Rule> rules;
    for (const Part& p : kParts)
        if (flag(file, p.key, false)) rules.push_back({p.cls, false, 0, 0});
    return rules;
}

}  // namespace

void sw_mod_start() {
    if (!sw::hud::watch()) {
        sw::mod::log("hide_ui: the HUD of this game is not the one this was made for - off.");
        return;
    }
    std::string file = settings_file();
    sw::mod::log("hide_ui: %s hides the HUD, Ctrl+%s the elements chosen in %s.", text(file, "key", "f6").c_str(),
                 text(file, "key", "f6").c_str(), file.c_str());
    bool was = false;
    while (sw::mod::sleep(50)) {
        file = settings_file();
        const int code = key_code(text(file, "key", "f6"));
        const bool now = down(code);
        const bool pressed = now && !was;
        was = now;
        if (!pressed) continue;
        if (down(kKeyLeftCtrl) || down(kKeyRightCtrl)) {
            sw::hud::set_rules(rules_of(file));   // edits of the settings apply at the next press
            sw::hud::rules_on(!sw::hud::rules_are_on());
            sw::mod::log("hide_ui: the chosen elements are %s.", sw::hud::rules_are_on() ? "hidden" : "shown");
            continue;
        }
        sw::hud::hide_all(!sw::hud::hidden_all());
        sw::mod::log("hide_ui: the HUD is %s.", sw::hud::hidden_all() ? "hidden" : "shown");
    }
    sw::hud::stop();
}

void sw_mod_stop() { sw::hud::stop(); }
