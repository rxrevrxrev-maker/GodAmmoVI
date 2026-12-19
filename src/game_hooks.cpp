#include "game_hooks.hpp"

#include "cheat_state.hpp"
#include "config.hpp"
#include "memory.hpp"

#include <Windows.h>
#include <ShlObj.h>
#include <intrin.h>

#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>

namespace godammo::hooks {

namespace {

// GTA VI 1.0.2.1 script native call context (AVX2-safe 128-byte return buffer used by callers).
struct Gta6NativeCallCtx {
    uint64_t* args;
    uint64_t* result;
    int32_t   arg_count;
    int32_t   reserved;
};

using NativeHandlerFn   = void(__fastcall*)(Gta6NativeCallCtx* ctx);
using ScrThreadInterpFn = void(__fastcall*)(void* script_thread);

// Verified GTA VI Xbox Series 1.0.2.1 native hashes (resolved dynamically via .pdata scan).
constexpr uint64_t kHashPlayerPedId               = 0x6471F11FF69D8A77ull;
constexpr uint64_t kHashDoesEntityExist           = 0xD1F0E9882BD42914ull;
constexpr uint64_t kHashIsEntityDead              = 0x18AFB44582A4E077ull;
constexpr uint64_t kHashSetEntityInvincible       = 0x3BD903475A3C78C9ull;
constexpr uint64_t kHashSetEntityCanBeDamaged     = 0x46F179E0F2F92ADDull;
constexpr uint64_t kHashSetPlayerInvincible       = 0x7FB384F8DD8F14DFull;
constexpr uint64_t kHashGetEntityHealth           = 0x158C3F087DC97878ull;
constexpr uint64_t kHashGetEntityMaxHealth        = 0x92E8F3C3EA28A89Full;
constexpr uint64_t kHashSetEntityHealth           = 0x742054EA53D89812ull;
constexpr uint64_t kHashSetPedInfiniteAmmoAll     = 0xB97496400434A90Cull;
constexpr uint64_t kHashSetPedInfiniteAmmoClip    = 0x494358BE0455E1F9ull;
constexpr uint64_t kHashRefillAmmoCurrentWeapon   = 0x543FAA0BF5D54848ull;
constexpr uint64_t kHashGetPedCurrentHeldWeapon   = 0xA8FED2547BDA3A0Full;
constexpr uint64_t kHashViGetPedVitalMax          = 0x9B2B5774602469A3ull;
constexpr uint64_t kHashViSetPedVital             = 0xC3357AF4A6E5DEC9ull;

// Resolved native handlers
NativeHandlerFn g_fn_player_ped_id             = nullptr;
NativeHandlerFn g_fn_does_entity_exist         = nullptr;
NativeHandlerFn g_fn_is_entity_dead            = nullptr;
NativeHandlerFn g_fn_set_entity_invincible     = nullptr;
NativeHandlerFn g_fn_set_entity_can_be_damaged = nullptr;
NativeHandlerFn g_fn_set_player_invincible     = nullptr;
NativeHandlerFn g_fn_get_entity_health         = nullptr;
NativeHandlerFn g_fn_get_entity_max_health     = nullptr;
NativeHandlerFn g_fn_set_entity_health         = nullptr;
NativeHandlerFn g_fn_set_inf_ammo_all          = nullptr;
NativeHandlerFn g_fn_set_inf_ammo_clip         = nullptr;
NativeHandlerFn g_fn_refill_ammo               = nullptr;
NativeHandlerFn g_fn_get_held_weapon           = nullptr;
NativeHandlerFn g_fn_get_vital_max             = nullptr;
NativeHandlerFn g_fn_set_vital                 = nullptr;

mem::InlineHook12 g_hook_scr_interp;
ScrThreadInterpFn g_orig_scr_interp = nullptr;

std::atomic<bool> g_initialized{false};
std::atomic<bool> g_shutting_down{false};
std::atomic_flag  g_tick_busy = ATOMIC_FLAG_INIT;
std::atomic<ULONGLONG> g_last_enforce_ms{0};
std::atomic<ULONGLONG> g_last_poll_ms{0};

std::mutex  g_log_mutex;
std::string g_config_path;
std::string g_log_path;

CheatController g_controller;

std::string dirname_of(const std::string& path) {
    const size_t pos = path.find_last_of("\\/");
    return (pos == std::string::npos) ? std::string{} : path.substr(0, pos);
}

bool dir_is_writable(const std::string& dir) {
    if (dir.empty()) return false;
    const std::string probe = dir + "\\.godammovi_write_test";
    HANDLE h = CreateFileA(probe.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

bool seh_call_native(NativeHandlerFn fn, uint64_t* args, int32_t arg_count, uint64_t* result) noexcept {
    if (!fn) return false;
    Gta6NativeCallCtx ctx{};
    ctx.args = args;
    ctx.result = result;
    ctx.arg_count = arg_count;
    ctx.reserved = 0;
    __try {
        fn(&ctx);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_title_tid(uint32_t& out_tid) noexcept {
    out_tid = 0xFFFFFFFFu;
    __try {
        const uintptr_t tls_array = static_cast<uintptr_t>(__readgsqword(0x58));
        if (!mem::is_canonical_ptr(tls_array)) return false;
        const uintptr_t slot0 = *reinterpret_cast<const uintptr_t*>(tls_array);
        if (!mem::is_canonical_ptr(slot0)) return false;

        thread_local uintptr_t cached_slot0 = 0;
        if (slot0 != cached_slot0) {
            if (!mem::is_readable(slot0 + 0x1454u, sizeof(uint32_t))) return false;
            cached_slot0 = slot0;
        }
        std::memcpy(&out_tid, reinterpret_cast<const void*>(slot0 + 0x1454u), sizeof(out_tid));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_tid = 0xFFFFFFFFu;
        return false;
    }
}

bool has_valid_title_thread_tls() noexcept {
    uint32_t tid = 0xFFFFFFFFu;
    return seh_read_title_tid(tid) && tid != 0xFFFFFFFFu;
}

// --- Typed native wrappers (verified against GTA VI 1.0.2.1 stubs) ---

PedGuid n_player_ped_id() noexcept {
    alignas(32) uint64_t args[4]{};
    alignas(32) uint64_t res[16]{};
    if (!seh_call_native(g_fn_player_ped_id, args, 0, res)) return {};
    return {res[0], res[1]};
}

bool n_does_entity_exist(PedGuid ped) noexcept {
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, 0, 0};
    alignas(32) uint64_t res[16]{};
    if (!seh_call_native(g_fn_does_entity_exist, args, 2, res)) return false;
    return (res[0] & 0xFFu) != 0u;
}

bool n_is_entity_dead(PedGuid ped) noexcept {
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, 0, 0};
    alignas(32) uint64_t res[16]{};
    if (!seh_call_native(g_fn_is_entity_dead, args, 2, res)) return false;
    return (res[0] & 0xFFu) != 0u;
}

void n_set_entity_invincible(PedGuid ped, bool on) noexcept {
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, on ? 1ull : 0ull, 0};
    alignas(32) uint64_t res[16]{};
    seh_call_native(g_fn_set_entity_invincible, args, 3, res);
}

void n_set_entity_can_be_damaged(PedGuid ped, bool can_damage) noexcept {
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, can_damage ? 1ull : 0ull, 0};
    alignas(32) uint64_t res[16]{};
    seh_call_native(g_fn_set_entity_can_be_damaged, args, 3, res);
}

void n_set_player_invincible(uint8_t player_idx, bool on) noexcept {
    alignas(32) uint64_t args[4]{static_cast<uint64_t>(player_idx), on ? 1ull : 0ull, 0, 0};
    alignas(32) uint64_t res[16]{};
    seh_call_native(g_fn_set_player_invincible, args, 2, res);
}

int32_t n_get_entity_health(PedGuid ped) noexcept {
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, 0, 0};
    alignas(32) uint64_t res[16]{};
    if (!seh_call_native(g_fn_get_entity_health, args, 2, res)) return 0;
    return static_cast<int32_t>(res[0]);
}

int32_t n_get_entity_max_health(PedGuid ped) noexcept {
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, 0, 0};
    alignas(32) uint64_t res[16]{};
    if (!seh_call_native(g_fn_get_entity_max_health, args, 3, res)) return 0;
    return static_cast<int32_t>(res[0]);
}

void n_set_entity_health(PedGuid ped, int32_t hp) noexcept {
    alignas(32) uint64_t args[8]{
        ped.lo, ped.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(hp)),
        0, 0, // instigator scrGuid = {0, 0}
        0,    // p3
        0,    // p4
        0
    };
    alignas(32) uint64_t res[16]{};
    seh_call_native(g_fn_set_entity_health, args, 7, res);
}

void n_set_inf_ammo_all(PedGuid ped, bool on) noexcept {
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, on ? 1ull : 0ull, 0};
    alignas(32) uint64_t res[16]{};
    seh_call_native(g_fn_set_inf_ammo_all, args, 3, res);
}

void n_set_inf_ammo_clip(PedGuid ped, bool on) noexcept {
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, on ? 1ull : 0ull, 0};
    alignas(32) uint64_t res[16]{};
    seh_call_native(g_fn_set_inf_ammo_clip, args, 3, res);
}

bool n_refill_ammo(PedGuid ped) noexcept {
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, 0, 0};
    alignas(32) uint64_t res[16]{};
    if (!seh_call_native(g_fn_refill_ammo, args, 2, res)) return false;
    return (res[0] & 0xFFu) != 0u;
}

uint32_t n_get_held_weapon(PedGuid ped) noexcept {
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, 0, 0};
    alignas(32) uint64_t res[16]{};
    if (!seh_call_native(g_fn_get_held_weapon, args, 2, res)) return 0;
    return static_cast<uint32_t>(res[0]);
}

float n_get_vital_max(PedGuid ped, int32_t idx) noexcept {
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, static_cast<uint64_t>(static_cast<uint32_t>(idx)), 0};
    alignas(32) uint64_t res[16]{};
    if (!seh_call_native(g_fn_get_vital_max, args, 3, res)) return 0.0f;
    float out = 0.0f;
    std::memcpy(&out, &res[0], sizeof(out));
    return out;
}

void n_set_vital(PedGuid ped, float val, int32_t idx) noexcept {
    uint32_t fbits = 0;
    std::memcpy(&fbits, &val, sizeof(fbits));
    alignas(32) uint64_t args[4]{ped.lo, ped.hi, static_cast<uint64_t>(fbits),
                                 static_cast<uint64_t>(static_cast<uint32_t>(idx))};
    alignas(32) uint64_t res[16]{};
    seh_call_native(g_fn_set_vital, args, 4, res);
}

void run_script_tick() noexcept {
    if (!has_valid_title_thread_tls()) return;

    auto& tel = telemetry();
    if (!tel.script_tick_seen.load(std::memory_order_relaxed)) {
        tel.script_tick_seen.store(true, std::memory_order_relaxed);
    }

    const ULONGLONG now = GetTickCount64();
    const ModConfig cfg = get_active_config();
    const bool any_enabled = cfg.god_mode || cfg.infinite_ammo || cfg.infinite_clip;
    const bool any_applied = g_controller.god_applied() || g_controller.inf_ammo_applied() || g_controller.inf_clip_applied();
    const bool dirty = consume_state_dirty();

    const ULONGLONG min_interval = (any_enabled || any_applied) ? 50ull : 250ull;
    const ULONGLONG last = any_enabled || any_applied ? g_last_enforce_ms.load(std::memory_order_relaxed)
                                                      : g_last_poll_ms.load(std::memory_order_relaxed);
    if (!dirty && (now - last) < min_interval) {
        return;
    }

    g_last_enforce_ms.store(now, std::memory_order_relaxed);
    g_last_poll_ms.store(now, std::memory_order_relaxed);

    const PedGuid ped = n_player_ped_id();
    const bool exists = ped.valid() && n_does_entity_exist(ped);
    tel.player_valid.store(exists, std::memory_order_relaxed);
    if (!exists) {
        tel.player_dead.store(false, std::memory_order_relaxed);
        tel.health.store(0, std::memory_order_relaxed);
        tel.max_health.store(0, std::memory_order_relaxed);
        tel.current_weapon_hash.store(0, std::memory_order_relaxed);
        if (dirty) {
            mark_state_dirty();
        }
        return;
    }

    TickSnapshot snap{};
    snap.ped = ped;
    snap.exists = true;
    snap.dead = n_is_entity_dead(ped);
    snap.health = n_get_entity_health(ped);
    snap.max_health = n_get_entity_max_health(ped);
    snap.req_heal = consume_heal_request();
    snap.req_refill = consume_refill_request();

    const TickActions act = g_controller.plan(cfg, snap);

    // 1. Independent God Mode execution
    if (act.set_god_on) {
        n_set_entity_invincible(ped, true);
        n_set_entity_can_be_damaged(ped, false);
        n_set_player_invincible(0, true);
    } else if (act.set_god_off) {
        n_set_entity_invincible(ped, false);
        n_set_entity_can_be_damaged(ped, true);
        n_set_player_invincible(0, false);
    }

    if (act.restore_hp_to_max && snap.max_health > 0) {
        n_set_entity_health(ped, snap.max_health);
        snap.health = snap.max_health;
    }

    if (act.restore_vitals && g_fn_get_vital_max && g_fn_set_vital) {
        for (int32_t i = 0; i < 6; ++i) {
            const float vmax = n_get_vital_max(ped, i);
            if (std::isfinite(vmax) && vmax > 0.0f) {
                n_set_vital(ped, vmax, i);
            }
        }
    }

    // 2. Independent Infinite Reserve Ammo execution
    if (act.set_inf_ammo_on) {
        n_set_inf_ammo_all(ped, true);
    } else if (act.set_inf_ammo_off) {
        n_set_inf_ammo_all(ped, false);
    }

    // 3. Independent No Reload / Infinite Clip execution
    if (act.set_inf_clip_on) {
        n_set_inf_ammo_clip(ped, true);
    } else if (act.set_inf_clip_off) {
        n_set_inf_ammo_clip(ped, false);
    }

    // 4. Current weapon ammo refill (on edge ON, character swap, or manual F10)
    if (act.refill_current_weapon) {
        n_refill_ammo(ped);
    }

    // Publish lightweight telemetry snapshot
    tel.player_dead.store(snap.dead, std::memory_order_relaxed);
    tel.health.store(snap.health, std::memory_order_relaxed);
    tel.max_health.store(snap.max_health, std::memory_order_relaxed);
    tel.current_weapon_hash.store(g_fn_get_held_weapon ? n_get_held_weapon(ped) : 0u, std::memory_order_relaxed);
    tel.god_applied.store(g_controller.god_applied(), std::memory_order_relaxed);
    tel.inf_ammo_applied.store(g_controller.inf_ammo_applied(), std::memory_order_relaxed);
    tel.inf_clip_applied.store(g_controller.inf_clip_applied(), std::memory_order_relaxed);
    tel.ticks_processed.fetch_add(1, std::memory_order_relaxed);
}

void __fastcall hook_scr_thread_interp(void* script_thread) {
    if (g_orig_scr_interp) {
        g_orig_scr_interp(script_thread);
    }
    if (g_shutting_down.load(std::memory_order_acquire)) return;

    static thread_local bool s_in_hook = false;
    if (s_in_hook) return;
    if (g_tick_busy.test_and_set(std::memory_order_acquire)) return;

    s_in_hook = true;
    run_script_tick();
    s_in_hook = false;
    g_tick_busy.clear(std::memory_order_release);
}

} // namespace

void init_paths(void* module_handle) {
    char buf[MAX_PATH]{};
    DWORD len = GetModuleFileNameA(static_cast<HMODULE>(module_handle), buf, MAX_PATH);
    std::string dir;
    if (len > 0 && len < MAX_PATH) {
        dir = dirname_of(std::string(buf, len));
    }

    if (!dir_is_writable(dir)) {
        char local_app[MAX_PATH]{};
        if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, local_app))) {
            dir = std::string(local_app) + "\\GodAmmoVI";
            CreateDirectoryA(dir.c_str(), nullptr);
        }
    }

    g_config_path = dir + "\\GodAmmoVI.ini";
    g_log_path = dir + "\\GodAmmoVI.log";
}

const std::string& config_path() noexcept {
    return g_config_path;
}

const std::string& log_path() noexcept {
    return g_log_path;
}

void log_line(const char* fmt, ...) {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_log_path.empty()) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char msg[1024]{};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    std::ofstream out(g_log_path, std::ios::app);
    if (out) {
        char prefix[64]{};
        std::snprintf(prefix, sizeof(prefix), "[%02u:%02u:%02u.%03u] ",
                      st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
        out << prefix << msg << "\n";
    }
}

bool try_initialize() {
    if (g_initialized.load(std::memory_order_acquire)) return true;

    mem::ImageInfo img{};
    if (!mem::find_scarlett_image(img)) {
        telemetry().image_found.store(false, std::memory_order_relaxed);
        return false;
    }
    telemetry().image_found.store(true, std::memory_order_relaxed);
    log_line("Found GTA VI 1.0.2.1 image at 0x%llX (.text=0x%llX size=0x%zX .pdata=0x%llX size=0x%zX ts=0x%08X)",
             static_cast<unsigned long long>(img.base),
             static_cast<unsigned long long>(img.text_base), img.text_size,
             static_cast<unsigned long long>(img.pdata_base), img.pdata_size, img.timestamp);

    // 1. Locate scrThread_interp (unique 24-byte AOB signature verified on GTA VI 1.0.2.1).
    int hits = 0;
    const uintptr_t scr_interp_va = mem::scan_pattern(
        img.text_base, img.text_size,
        "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC D8 04 00 00 C5 F9 7F B4 24",
        true, &hits);
    if (!scr_interp_va) {
        set_status_message("scrThread_interp pattern mismatch (unsupported build).");
        log_line("  [FAIL] scrThread_interp (hits=%d)", hits);
        return false;
    }
    log_line("  [OK] scrThread_interp -> RVA 0x%07llX (hits=%d)",
             static_cast<unsigned long long>(scr_interp_va - img.base), hits);

    // 2. Resolve native handlers dynamically via self-identifying .pdata stubs.
    mem::NativeTarget targets[] = {
        {kHashPlayerPedId, 0},             // 0
        {kHashDoesEntityExist, 0},         // 1
        {kHashIsEntityDead, 0},            // 2
        {kHashSetEntityInvincible, 0},     // 3
        {kHashSetEntityCanBeDamaged, 0},   // 4
        {kHashSetPlayerInvincible, 0},     // 5
        {kHashGetEntityHealth, 0},         // 6
        {kHashGetEntityMaxHealth, 0},      // 7
        {kHashSetEntityHealth, 0},         // 8
        {kHashSetPedInfiniteAmmoAll, 0},   // 9
        {kHashSetPedInfiniteAmmoClip, 0},  // 10
        {kHashRefillAmmoCurrentWeapon, 0}, // 11
        {kHashGetPedCurrentHeldWeapon, 0}, // 12 (optional telemetry)
        {kHashViGetPedVitalMax, 0},        // 13 (optional vitals heal)
        {kHashViSetPedVital, 0},           // 14 (optional vitals heal)
    };
    static constexpr const char* kNames[] = {
        "PLAYER_PED_ID",
        "DOES_ENTITY_EXIST",
        "IS_ENTITY_DEAD",
        "SET_ENTITY_INVINCIBLE",
        "SET_ENTITY_CAN_BE_DAMAGED",
        "SET_PLAYER_INVINCIBLE",
        "GET_ENTITY_HEALTH",
        "GET_ENTITY_MAX_HEALTH",
        "SET_ENTITY_HEALTH",
        "_SET_PED_INFINITE_AMMO_ALL",
        "_SET_PED_INFINITE_AMMO_CLIP",
        "_REFILL_AMMO_IN_CURRENT_PED_WEAPON",
        "_GET_PED_CURRENT_HELD_WEAPON",
        "VI_GET_PED_VITAL_MAX",
        "VI_SET_PED_VITAL",
    };

    uint32_t total_stubs = 0;
    const size_t target_count = sizeof(targets) / sizeof(targets[0]);
    const uint32_t found = mem::scan_native_handlers_pdata(img, targets, target_count, &total_stubs);

    telemetry().stubs_scanned.store(total_stubs, std::memory_order_relaxed);
    telemetry().natives_total.store(static_cast<uint32_t>(target_count), std::memory_order_relaxed);
    telemetry().natives_found.store(found, std::memory_order_relaxed);

    for (size_t i = 0; i < target_count; ++i) {
        if (targets[i].address) {
            log_line("  [OK] %-34s -> RVA 0x%07llX", kNames[i],
                     static_cast<unsigned long long>(targets[i].address - img.base));
        } else {
            log_line("  [MISS] %-32s (hash=0x%016llX)", kNames[i],
                     static_cast<unsigned long long>(targets[i].hash));
        }
    }

    // Require core 12 natives (0..11).
    for (size_t i = 0; i < 12; ++i) {
        if (!targets[i].address) {
            set_status_message("Native handler mismatch (unsupported GTA VI build).");
            log_line("Aborting hook install: missing required native %s (scanned %u stubs).",
                     kNames[i], total_stubs);
            return false;
        }
    }

    g_fn_player_ped_id             = reinterpret_cast<NativeHandlerFn>(targets[0].address);
    g_fn_does_entity_exist         = reinterpret_cast<NativeHandlerFn>(targets[1].address);
    g_fn_is_entity_dead            = reinterpret_cast<NativeHandlerFn>(targets[2].address);
    g_fn_set_entity_invincible     = reinterpret_cast<NativeHandlerFn>(targets[3].address);
    g_fn_set_entity_can_be_damaged = reinterpret_cast<NativeHandlerFn>(targets[4].address);
    g_fn_set_player_invincible     = reinterpret_cast<NativeHandlerFn>(targets[5].address);
    g_fn_get_entity_health         = reinterpret_cast<NativeHandlerFn>(targets[6].address);
    g_fn_get_entity_max_health     = reinterpret_cast<NativeHandlerFn>(targets[7].address);
    g_fn_set_entity_health         = reinterpret_cast<NativeHandlerFn>(targets[8].address);
    g_fn_set_inf_ammo_all          = reinterpret_cast<NativeHandlerFn>(targets[9].address);
    g_fn_set_inf_ammo_clip         = reinterpret_cast<NativeHandlerFn>(targets[10].address);
    g_fn_refill_ammo               = reinterpret_cast<NativeHandlerFn>(targets[11].address);
    g_fn_get_held_weapon           = reinterpret_cast<NativeHandlerFn>(targets[12].address);
    g_fn_get_vital_max             = reinterpret_cast<NativeHandlerFn>(targets[13].address);
    g_fn_set_vital                 = reinterpret_cast<NativeHandlerFn>(targets[14].address);

    // 3. Install 12-byte inline detour on scrThread_interp.
    static constexpr uint8_t kExpectedPrologue[12] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53
    };
    if (!g_hook_scr_interp.install(scr_interp_va, reinterpret_cast<void*>(&hook_scr_thread_interp), kExpectedPrologue)) {
        set_status_message("Failed to install scrThread hook (already hooked?).");
        log_line("InlineHook12 install failed at 0x%llX", static_cast<unsigned long long>(scr_interp_va));
        return false;
    }

    g_orig_scr_interp = reinterpret_cast<ScrThreadInterpFn>(g_hook_scr_interp.trampoline());
    g_initialized.store(true, std::memory_order_release);
    telemetry().hooks_ready.store(true, std::memory_order_relaxed);
    set_status_message("Active - GTA VI 1.0.2.1 hooked");
    log_line("GodAmmoVI initialized successfully! (%u/%zu natives, %u stubs scanned)",
             found, target_count, total_stubs);
    return true;
}

bool is_initialized() noexcept {
    return g_initialized.load(std::memory_order_acquire);
}

void shutdown() noexcept {
    g_shutting_down.store(true, std::memory_order_release);
    g_hook_scr_interp.uninstall();
    g_initialized.store(false, std::memory_order_release);
    telemetry().hooks_ready.store(false, std::memory_order_relaxed);
}

} // namespace godammo::hooks
