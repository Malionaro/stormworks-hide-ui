// hide_ui - "Hide UI without Photo Mode": a key hides the in-game HUD while you keep playing, a second key hides only the elements
// chosen in the settings (clock, notifications, money, status bars, tool bar). For the SWML loader (mod.ini, settings.default.ini,
// the export swml_mod_init) and for swinject (SW_MOD) alike; the work is sw/hud.hpp (REPORT 3.154n, 3.173), the code of qol's hud part.
//
// SWML: the loader calls swml_mod_init(api, mod) after it loaded the DLL; this mod does not use the loader's table (its own hooks come
// from sw/hud.hpp through the runtime, which DllMain started) and returns 1 = running. The settings are read from settings.ini next to
// the DLL (the file the SWML manager writes; settings.default.ini when there is none), again at every key press.
//
// Not hidden: the crosshair and the version text (they are not in the HUD tree). Only the HUD of the game world (not the editors).

#include "sw/hook.hpp"
#include "sw/hud.hpp"
#include "sw/input.hpp"
#include "sw/mod.hpp"
#include "sw/runtime.hpp"

#include <windows.h>

#include <cctype>
#include <cstdio>
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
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

bool exists(const std::string& p) { return GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

// SWML: next to the DLL. DeltaLauncher / swinject load a copy from %TEMP%, so there the folder <game>\mods\hide_ui is asked too.
std::string settings_file() {
    const std::string dir = folder();
    if (exists(dir + "\\settings.ini")) return dir + "\\settings.ini";
    if (exists(dir + "\\settings.default.ini")) return dir + "\\settings.default.ini";
    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string game(exe);
    game = game.substr(0, game.find_last_of("\\/"));
    const std::string mine = game + "\\mods\\hide_ui";
    if (exists(mine + "\\settings.ini")) return mine + "\\settings.ini";
    return mine + "\\settings.default.ini";   // missing: the defaults below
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
    bool on;   // the default when the settings have no line (the same as settings.default.ini)
};
const Part kParts[] = {
    {"clock", "c_ui_element_time_date_panel", true},
    {"notifications", "c_ui_element_notification_system", true},
    {"minimap_icon", "c_ui_element_minimap_notification_panel", true},
    {"money", "currency_display::c_ui_element_hud_interface", true},
    {"status_bars", "c_ui_element_hud_stats", false},
    {"tool_bar", "c_ui_element_inventory_bar", false},
};

std::vector<sw::hud::Rule> rules_of(const std::string& file) {
    std::vector<sw::hud::Rule> rules;
    for (const Part& p : kParts)
        if (flag(file, p.key, p.on)) rules.push_back({p.cls, false, 0, 0});
    return rules;
}

// ---- probe (settings [probe] sprites=1): which code looks up which UI sprite by name, to find the crosshair (REPORT 3.324) ----
// string_map_find_entry 0x1df300 (ui, mm_string* name): the name is a pointer at + 0 and a length at + 8. An entry hook records
// (caller RVA, name); a new pair is logged once, every 5 s the pairs with their calls a second.
constexpr std::uint32_t kRvaFindSprite = 0x1df300;
std::mutex g_probe_lock;
std::map<std::pair<std::uint32_t, std::string>, long long> g_probe;
std::uintptr_t g_base = 0;

void on_find(void*, void*) {
    const auto* name = reinterpret_cast<const std::uint8_t*>(sw::Hook::arg(1));
    const std::uintptr_t slot = sw::Hook::return_slot();
    if (!name || !slot) return;
    const char* text = *reinterpret_cast<const char* const*>(name);
    const std::uint32_t len = *reinterpret_cast<const std::uint32_t*>(name + 8);
    if (!text || len == 0 || len > 64) return;
    const std::uintptr_t ret = *reinterpret_cast<const std::uintptr_t*>(slot);
    const std::uint32_t rva = ret > g_base ? static_cast<std::uint32_t>(ret - g_base) : 0;
    std::lock_guard<std::mutex> lock(g_probe_lock);
    auto& n = g_probe[{rva, std::string(text, len)}];
    if (n++ == 0) sw::mod::log("hide_ui probe: new - sprite \"%.*s\" looked up from 0x%x", static_cast<int>(len), text, rva);
}

void probe_report() {
    std::lock_guard<std::mutex> lock(g_probe_lock);
    std::string line;
    for (auto& kv : g_probe) {
        if (kv.second == 0) continue;
        char part[128];
        std::snprintf(part, sizeof part, " %s@0x%x %.0f/s;", kv.first.second.c_str(), kv.first.first, kv.second / 5.0);
        line += part;
        kv.second = 0;
    }
    if (!line.empty()) sw::mod::log("hide_ui probe 5s:%s", line.c_str());
}

// ---- probe 2 (settings [probe] elements=1): the UI elements the world's UI update 0x7aec00 switches every frame (REPORT 3.325) ----
// 0x7aec00 (rcx = the simulation, called once from 0x84d746) sets the visible byte (+ 0x1c) of elements held at simulation + 0x2a00 ..
// + 0x2c80 ("photo mode off and <condition>"). The entry hook keeps rcx; every 2 s the elements there are listed with class, box and
// visible byte, a line only when one changed. The crosshair is the one near the centre that stays visible when F6 hides the HUD.
constexpr std::uint32_t kRvaWorldUi = 0x7aec00;
std::atomic<std::uintptr_t> g_sim{0};
// ---- crosshair and key hints (0.1.1-beta; Test 88, REPORT 3.326) ----
// The world's UI update 0x7aec00 (rcx = the simulation) owns, among others: + 0x2a00 c_ui_element_circle at the screen centre, 0.03 x
// 0.03 (the crosshair; its visible byte reads 0 while it is drawn, so its size is what we change), + 0x2a08 c_ui_element_capsule_tooltip
// (the key hint under the centre) with + 0x2a10 c_ui_element_list_container and + 0x2a18 c_ui_vehicle_component_data_table. A detour runs
// the game's update and then, while F6 hides the HUD, sets the circle's size to 0 (the old size comes back on F6 again) and the hint's
// visible bytes to 0 - every frame after the game wrote them, before the frame is drawn. Each element's class is checked first.
// five arguments: the fifth is a stack argument (0x84d734 stores it, 0x7aec76 reads [rbp + 0x60]); passing four crashed the game
using WorldUi = void (*)(void*, void*, void*, void*, void*);
WorldUi g_world_ui = nullptr;
std::atomic<bool> g_hide_world{false};
std::atomic<bool> g_hide_cross{true}, g_hide_hints{true};
std::uintptr_t g_cross_elem = 0;   // the circle whose size we keep (game thread only)
float g_cross_size[2] = {};
std::atomic<bool> g_probe2{false};

std::uintptr_t elem_at(std::uintptr_t sim, std::uint32_t off, const char* cls) {
    const std::uintptr_t e = *reinterpret_cast<const std::uintptr_t*>(sim + off);
    if (!e) return 0;
    return sw::Runtime::get().class_of(e) == cls ? e : 0;
}

void fix_world(std::uintptr_t sim) {
    const bool hide = g_hide_world.load(std::memory_order_relaxed);
    if (const std::uintptr_t c = elem_at(sim, 0x2a00, "c_ui_element_circle")) {
        float* wh = reinterpret_cast<float*>(c + 0x10);
        if (hide && g_hide_cross.load(std::memory_order_relaxed)) {
            if (g_cross_elem != c) {
                g_cross_elem = c;
                g_cross_size[0] = wh[0], g_cross_size[1] = wh[1];
            }
            wh[0] = 0, wh[1] = 0;
        } else if (g_cross_elem == c) {
            wh[0] = g_cross_size[0], wh[1] = g_cross_size[1];
            g_cross_elem = 0;
        }
    }
    // The game switches the capsule every frame, but not the two elements inside it that hold the text: their visible byte is kept
    // before it is set to 0 and written back when the HUD is shown (0.1.1: the text stayed away after the first F6).
    const struct {
        std::uint32_t off;
        const char* cls;
    } hints[] = {{0x2a08, "c_ui_element_capsule_tooltip"}, {0x2a10, "c_ui_element_list_container"}, {0x2a18, "c_ui_vehicle_component_data_table"}};
    static std::uintptr_t held[3] = {};
    static std::uint8_t kept[3] = {};
    const bool hide_hints = hide && g_hide_hints.load(std::memory_order_relaxed);
    for (int i = 0; i < 3; ++i) {
        const std::uintptr_t e = elem_at(sim, hints[i].off, hints[i].cls);
        if (hide_hints && e) {
            auto* vis = reinterpret_cast<std::uint8_t*>(e + 0x1c);
            if (held[i] != e) {
                held[i] = e;
                kept[i] = *vis;
            }
            *vis = 0;
        } else if (held[i]) {
            if (e == held[i] && i > 0) *reinterpret_cast<std::uint8_t*>(e + 0x1c) = kept[i];   // the capsule (i = 0) the game sets itself
            held[i] = 0;
        }
    }
}

void world_ui_detour(void* sim, void* a, void* b, void* c, void* d) {
    g_world_ui(sim, a, b, c, d);
    const auto s = reinterpret_cast<std::uintptr_t>(sim);
    g_sim.store(s, std::memory_order_relaxed);
    if (s) fix_world(s);
}

bool readable(std::uintptr_t p, std::size_t n) {
    MEMORY_BASIC_INFORMATION mi{};
    if (!p || VirtualQuery(reinterpret_cast<const void*>(p), &mi, sizeof mi) != sizeof mi || mi.State != MEM_COMMIT) return false;
    if (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    return p + n <= reinterpret_cast<std::uintptr_t>(mi.BaseAddress) + mi.RegionSize;
}

std::map<std::uint32_t, std::string> g_last;
void elements_report() {
    const std::uintptr_t sim = g_sim.load(std::memory_order_relaxed);
    if (!sim || !readable(sim + 0x2a00, 0x280)) return;
    auto& rt = sw::Runtime::get();
    for (std::uint32_t off = 0x2a00; off < 0x2c80; off += 8) {
        const std::uintptr_t e = *reinterpret_cast<const std::uintptr_t*>(sim + off);
        std::string line;
        if (e && readable(e, 0x20)) {
            const std::string cls(rt.class_of(e));
            if (!cls.empty()) {
                const float* box = reinterpret_cast<const float*>(e + 8);
                char buf[200];
                std::snprintf(buf, sizeof buf, "%s x %.2f y %.2f w %.2f h %.2f visible %d", cls.c_str(), box[0], box[1], box[2], box[3],
                              *reinterpret_cast<const std::uint8_t*>(e + 0x1c));
                line = buf;
            }
        }
        auto& last = g_last[off];
        if (line != last) {
            if (!line.empty()) sw::mod::log("hide_ui probe2: sim+0x%x %s", off, line.c_str());
            last = line;
        }
    }
}

}  // namespace

void sw_mod_start() {
    bool probe2 = GetPrivateProfileIntA("probe", "elements", -1, settings_file().c_str()) == 1;
    if (!probe2) probe2 = GetPrivateProfileIntA("probe", "elements", 0, (folder() + "\\settings.default.ini").c_str()) == 1;
    g_probe2 = probe2;
    {
        std::string why;
        void* at = const_cast<void*>(sw::mod::rt().at_rva(kRvaWorldUi));
        if (at && sw::Hook::install_detour(at, reinterpret_cast<void*>(&world_ui_detour), reinterpret_cast<void**>(&g_world_ui), why) ==
                      sw::HookStatus::ok)
            sw::mod::log("hide_ui: F6 also hides the crosshair and the key hints%s", probe2 ? " (probe2: elements logged when they change)" : "");
        else
            sw::mod::log("hide_ui: the crosshair and the key hints stay - %s", why.c_str());
    }
    int probe = GetPrivateProfileIntA("probe", "sprites", -1, settings_file().c_str());   // an older settings.ini has no [probe]
    if (probe < 0) probe = GetPrivateProfileIntA("probe", "sprites", 0, (folder() + "\\settings.default.ini").c_str());
    if (probe != 0) {
        g_base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        std::string why;
        void* at = const_cast<void*>(sw::mod::rt().at_rva(kRvaFindSprite));
        if (at && sw::Hook::install(at, &on_find, nullptr, why) == sw::HookStatus::ok)
            sw::mod::log("hide_ui probe: sprite lookups are logged (settings [probe] sprites=0 turns it off)");
        else
            sw::mod::log("hide_ui probe: not installed - %s", why.c_str());
    }
    if (!sw::hud::watch()) {
        sw::mod::log("hide_ui: the HUD of this game is not the one this was made for - off.");
        return;
    }
    std::string file = settings_file();
    sw::mod::log("hide_ui: %s hides the HUD, Ctrl+%s the elements chosen in %s.", text(file, "key", "f6").c_str(),
                 text(file, "key", "f6").c_str(), file.c_str());
    bool was = false;
    int ticks = 0;
    while (sw::mod::sleep(50)) {
        if (++ticks % 100 == 0) probe_report();
        if (ticks % 40 == 0 && g_probe2.load()) elements_report();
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
        g_hide_cross = flag(file, "crosshair", true);
        g_hide_hints = flag(file, "hints", true);
        g_hide_world = sw::hud::hidden_all();
        sw::mod::log("hide_ui: the HUD is %s.", sw::hud::hidden_all() ? "hidden" : "shown");
    }
    sw::hud::stop();
}

void sw_mod_stop() { sw::hud::stop(); }
