#include "config.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>

namespace godammo {

namespace {

std::mutex g_cfg_mutex;
ModConfig g_active_cfg{};

std::mutex g_status_mutex;
std::string g_status_msg = "Waiting for GTA VI 1.0.2.1...";

ModTelemetry g_telemetry{};

std::atomic<bool> g_req_heal{false};
std::atomic<bool> g_req_refill{false};
std::atomic<bool> g_state_dirty{true};

std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

std::string to_lower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool parse_bool(const std::string& v, bool& out) {
    const std::string lv = to_lower(trim(v));
    if (lv == "1" || lv == "true" || lv == "yes" || lv == "on") {
        out = true;
        return true;
    }
    if (lv == "0" || lv == "false" || lv == "no" || lv == "off") {
        out = false;
        return true;
    }
    return false;
}

bool parse_int(const std::string& v, int& out, int lo, int hi) {
    const std::string tv = trim(v);
    if (tv.empty()) return false;
    char* end = nullptr;
    const long val = std::strtol(tv.c_str(), &end, 0);
    if (end == tv.c_str() || *end != '\0') return false;
    out = std::clamp(static_cast<int>(val), lo, hi);
    return true;
}

} // namespace

ModConfig get_active_config() noexcept {
    std::lock_guard<std::mutex> lock(g_cfg_mutex);
    return g_active_cfg;
}

void set_active_config(const ModConfig& cfg) noexcept {
    {
        std::lock_guard<std::mutex> lock(g_cfg_mutex);
        g_active_cfg = cfg;
    }
    mark_state_dirty();
}

void set_god_mode(bool enabled) noexcept {
    {
        std::lock_guard<std::mutex> lock(g_cfg_mutex);
        g_active_cfg.god_mode = enabled;
    }
    mark_state_dirty();
}

bool toggle_god_mode() noexcept {
    bool now = false;
    {
        std::lock_guard<std::mutex> lock(g_cfg_mutex);
        g_active_cfg.god_mode = !g_active_cfg.god_mode;
        now = g_active_cfg.god_mode;
    }
    mark_state_dirty();
    return now;
}

void set_infinite_ammo(bool enabled) noexcept {
    {
        std::lock_guard<std::mutex> lock(g_cfg_mutex);
        g_active_cfg.infinite_ammo = enabled;
    }
    mark_state_dirty();
}

bool toggle_infinite_ammo() noexcept {
    bool now = false;
    {
        std::lock_guard<std::mutex> lock(g_cfg_mutex);
        g_active_cfg.infinite_ammo = !g_active_cfg.infinite_ammo;
        now = g_active_cfg.infinite_ammo;
    }
    mark_state_dirty();
    return now;
}

void set_infinite_clip(bool enabled) noexcept {
    {
        std::lock_guard<std::mutex> lock(g_cfg_mutex);
        g_active_cfg.infinite_clip = enabled;
    }
    mark_state_dirty();
}

bool toggle_infinite_clip() noexcept {
    bool now = false;
    {
        std::lock_guard<std::mutex> lock(g_cfg_mutex);
        g_active_cfg.infinite_clip = !g_active_cfg.infinite_clip;
        now = g_active_cfg.infinite_clip;
    }
    mark_state_dirty();
    return now;
}

void request_heal_now() noexcept {
    g_req_heal.store(true, std::memory_order_release);
    mark_state_dirty();
}

void request_refill_ammo_now() noexcept {
    g_req_refill.store(true, std::memory_order_release);
    mark_state_dirty();
}

bool consume_heal_request() noexcept {
    return g_req_heal.exchange(false, std::memory_order_acq_rel);
}

bool consume_refill_request() noexcept {
    return g_req_refill.exchange(false, std::memory_order_acq_rel);
}

void mark_state_dirty() noexcept {
    g_state_dirty.store(true, std::memory_order_release);
}

bool consume_state_dirty() noexcept {
    return g_state_dirty.exchange(false, std::memory_order_acq_rel);
}

void set_status_message(const std::string& msg) {
    std::lock_guard<std::mutex> lock(g_status_mutex);
    g_status_msg = msg;
}

std::string get_status_message() {
    std::lock_guard<std::mutex> lock(g_status_mutex);
    return g_status_msg;
}

ModTelemetry& telemetry() noexcept {
    return g_telemetry;
}

bool load_config_file(const std::string& path, ModConfig& cfg) {
    std::ifstream in(path);
    if (!in) return false;

    std::string line;
    while (std::getline(in, line)) {
        const size_t hash = line.find('#');
        const size_t semi = line.find(';');
        const size_t cut = std::min(hash, semi);
        if (cut != std::string::npos) {
            line.resize(cut);
        }
        line = trim(line);
        if (line.empty() || line[0] == '[') continue;

        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        const std::string key = to_lower(trim(line.substr(0, eq)));
        const std::string val = trim(line.substr(eq + 1));

        if (key == "god_mode") parse_bool(val, cfg.god_mode);
        else if (key == "keep_hp_full") parse_bool(val, cfg.keep_hp_full);
        else if (key == "infinite_ammo") parse_bool(val, cfg.infinite_ammo);
        else if (key == "infinite_clip") parse_bool(val, cfg.infinite_clip);
        else if (key == "language") parse_int(val, cfg.language, 0, 1);
        else if (key == "show_status_hud") parse_bool(val, cfg.show_status_hud);
        else if (key == "show_diagnostics") parse_bool(val, cfg.show_diagnostics);
        else if (key == "hotkey_menu") parse_int(val, cfg.hotkey_menu, 0, 255);
        else if (key == "hotkey_god") parse_int(val, cfg.hotkey_god, 0, 255);
        else if (key == "hotkey_inf_ammo") parse_int(val, cfg.hotkey_inf_ammo, 0, 255);
        else if (key == "hotkey_inf_clip") parse_int(val, cfg.hotkey_inf_clip, 0, 255);
        else if (key == "hotkey_heal") parse_int(val, cfg.hotkey_heal, 0, 255);
        else if (key == "hotkey_refill") parse_int(val, cfg.hotkey_refill, 0, 255);
    }
    return true;
}

bool save_config_file(const std::string& path, const ModConfig& cfg) {
    std::ofstream out(path, std::ios::trunc);
    if (!out) return false;

    out << "# GodAmmoVI Configuration (GTA VI Xbox Series 1.0.2.1 via VODKA)\n";
    out << "# Virtual-key codes can be decimal or hex (e.g. 0x74 = F5, 0x75 = F6, 0x2D = Insert)\n\n";
    out << "[features]\n";
    out << "god_mode = " << (cfg.god_mode ? 1 : 0) << "\n";
    out << "keep_hp_full = " << (cfg.keep_hp_full ? 1 : 0) << "\n";
    out << "infinite_ammo = " << (cfg.infinite_ammo ? 1 : 0) << "\n";
    out << "infinite_clip = " << (cfg.infinite_clip ? 1 : 0) << "\n\n";
    out << "[ui]\n";
    out << "language = " << cfg.language << " # 0 = English, 1 = Russian\n";
    out << "show_status_hud = " << (cfg.show_status_hud ? 1 : 0) << "\n";
    out << "show_diagnostics = " << (cfg.show_diagnostics ? 1 : 0) << "\n\n";
    out << "[hotkeys]\n";
    char buf[32]{};
    auto write_vk = [&](const char* name, int vk) {
        std::snprintf(buf, sizeof(buf), "0x%02X", vk & 0xFF);
        out << name << " = " << buf << "\n";
    };
    write_vk("hotkey_menu", cfg.hotkey_menu);
    write_vk("hotkey_god", cfg.hotkey_god);
    write_vk("hotkey_inf_ammo", cfg.hotkey_inf_ammo);
    write_vk("hotkey_inf_clip", cfg.hotkey_inf_clip);
    write_vk("hotkey_heal", cfg.hotkey_heal);
    write_vk("hotkey_refill", cfg.hotkey_refill);
    return static_cast<bool>(out);
}

std::string vk_name(int vk) {
    if (vk <= 0) return "None";
    if (vk >= 0x70 && vk <= 0x87) {
        return "F" + std::to_string(vk - 0x70 + 1);
    }
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) {
        return std::string(1, static_cast<char>(vk));
    }
    if (vk >= 0x60 && vk <= 0x69) {
        return "Num" + std::to_string(vk - 0x60);
    }
    switch (vk) {
        case 0x2D: return "Insert";
        case 0x2E: return "Delete";
        case 0x24: return "Home";
        case 0x23: return "End";
        case 0x21: return "PgUp";
        case 0x22: return "PgDn";
        case 0xA1: return "RShift";
        case 0xA3: return "RCtrl";
        case 0xA5: return "RAlt";
        default: {
            char buf[16]{};
            std::snprintf(buf, sizeof(buf), "0x%02X", vk & 0xFF);
            return std::string(buf);
        }
    }
}

} // namespace godammo
