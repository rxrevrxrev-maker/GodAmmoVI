#include "config.hpp"
#include "game_hooks.hpp"
#include "overlay.hpp"

#include <Windows.h>

#include <atomic>

namespace {

std::atomic<bool> g_running{false};
HMODULE g_self_module = nullptr;

DWORD WINAPI init_worker(LPVOID /*param*/) {
    // Pin module so no host can prematurely FreeLibrary() while the hook/overlay threads run.
    HMODULE pinned = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       reinterpret_cast<LPCWSTR>(&init_worker), &pinned);

    godammo::hooks::init_paths(g_self_module);
    godammo::hooks::log_line("GodAmmoVI v1.0.0 loaded - waiting for GTA VI 1.0.2.1 image...");

    godammo::ModConfig cfg{};
    if (godammo::load_config_file(godammo::hooks::config_path(), cfg)) {
        godammo::set_active_config(cfg);
        godammo::hooks::log_line("Loaded config from %s (god=%d ammo=%d clip=%d)",
                                 godammo::hooks::config_path().c_str(),
                                 cfg.god_mode ? 1 : 0, cfg.infinite_ammo ? 1 : 0, cfg.infinite_clip ? 1 : 0);
    } else {
        godammo::set_active_config(cfg);
        godammo::save_config_file(godammo::hooks::config_path(), cfg);
    }

    HANDLE ov = CreateThread(nullptr, 0, [](LPVOID) -> DWORD {
        godammo::overlay::run_loop();
        return 0;
    }, nullptr, 0, nullptr);
    if (ov) CloseHandle(ov);

    // Retry until VODKA maps game_scarlett_master.exe into memory.
    bool saw_image = false;
    while (g_running.load(std::memory_order_acquire) && !godammo::hooks::is_initialized()) {
        if (!saw_image) {
            if (godammo::hooks::try_initialize()) {
                break;
            }
            if (godammo::telemetry().image_found.load(std::memory_order_relaxed)) {
                saw_image = true;
                Sleep(1500);
            } else {
                Sleep(500);
            }
        } else {
            Sleep(1500);
            if (godammo::hooks::try_initialize()) break;
            if (godammo::telemetry().natives_total.load(std::memory_order_relaxed) > 0 &&
                godammo::telemetry().natives_found.load(std::memory_order_relaxed) < 12) {
                break;
            }
        }
    }
    return 0;
}

void start_mod(HMODULE hmodule) {
    if (g_running.exchange(true)) return;
    g_self_module = hmodule;
    HANDLE th = CreateThread(nullptr, 0, init_worker, nullptr, 0, nullptr);
    if (th) CloseHandle(th);
}

void stop_mod(bool process_terminating) {
    if (!g_running.exchange(false)) return;
    godammo::overlay::request_stop();
    if (!process_terminating) {
        godammo::hooks::shutdown();
    }
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    switch (ul_reason_for_call) {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(hModule);
            start_mod(hModule);
            break;
        case DLL_PROCESS_DETACH:
            stop_mod(lpReserved != nullptr);
            break;
    }
    return TRUE;
}
