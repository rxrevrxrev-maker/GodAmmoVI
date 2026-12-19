#pragma once

#include <atomic>
#include <cstdint>
#include <string>

namespace godammo {

enum class UiLanguage : int {
    English = 0,
    Russian = 1,
};

struct ModConfig {
    // Independent feature toggles
    bool god_mode = false;        // Separate function: invincibility + can't be damaged + optional HP lock
    bool keep_hp_full = true;     // While God Mode is ON and alive, keep HP topped up to max HP
    bool infinite_ammo = false;   // Separate function: infinite reserve ammo for all weapons
    bool infinite_clip = false;   // Separate function: no reload (infinite magazine/clip)

    // UI options
    int language = static_cast<int>(UiLanguage::Russian);
    bool show_status_hud = true;
    bool show_diagnostics = false;

    // Virtual-key hotkeys (defaults avoid F1 UnVItect, F4 ViceMenu, Right Shift BurnoutDriftVI)
    int hotkey_menu = 0x74;       // VK_F5
    int hotkey_god = 0x75;        // VK_F6
    int hotkey_inf_ammo = 0x76;   // VK_F7
    int hotkey_inf_clip = 0x77;   // VK_F8
    int hotkey_heal = 0x78;       // VK_F9
    int hotkey_refill = 0x79;     // VK_F10
};

struct ModTelemetry {
    std::atomic<bool> image_found{false};
    std::atomic<bool> hooks_ready{false};
    std::atomic<bool> script_tick_seen{false};
    std::atomic<uint32_t> natives_found{0};
    std::atomic<uint32_t> natives_total{0};
    std::atomic<uint32_t> stubs_scanned{0};

    std::atomic<bool> player_valid{false};
    std::atomic<bool> player_dead{false};
    std::atomic<int> health{0};
    std::atomic<int> max_health{0};
    std::atomic<uint32_t> current_weapon_hash{0};

    std::atomic<bool> god_applied{false};
    std::atomic<bool> inf_ammo_applied{false};
    std::atomic<bool> inf_clip_applied{false};
    std::atomic<uint64_t> ticks_processed{0};
};

// Thread-safe active config access
ModConfig get_active_config() noexcept;
void set_active_config(const ModConfig& cfg) noexcept;

// Separate toggle helpers for hotkeys / UI / external control
void set_god_mode(bool enabled) noexcept;
bool toggle_god_mode() noexcept;
void set_infinite_ammo(bool enabled) noexcept;
bool toggle_infinite_ammo() noexcept;
void set_infinite_clip(bool enabled) noexcept;
bool toggle_infinite_clip() noexcept;

// One-shot action requests (consumed safely on the game script thread)
void request_heal_now() noexcept;
void request_refill_ammo_now() noexcept;
bool consume_heal_request() noexcept;
bool consume_refill_request() noexcept;

// Force immediate re-evaluation on next script tick (after toggle/action)
void mark_state_dirty() noexcept;
bool consume_state_dirty() noexcept;

// Status string (mutex-protected)
void set_status_message(const std::string& msg);
std::string get_status_message();

// Global telemetry snapshot
ModTelemetry& telemetry() noexcept;

// INI persistence
bool load_config_file(const std::string& path, ModConfig& cfg);
bool save_config_file(const std::string& path, const ModConfig& cfg);

// Human-readable virtual-key label (e.g., 0x74 -> "F5")
std::string vk_name(int vk);

} // namespace godammo
