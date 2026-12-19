#include "overlay.hpp"

#include "config.hpp"
#include "game_hooks.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi.h>

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <string>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace godammo::overlay {

namespace {

std::atomic<bool> g_stop{false};
std::atomic<bool> g_click_through{true};
HWND g_overlay_hwnd = nullptr;
ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_ctx = nullptr;
IDXGISwapChain* g_swapchain = nullptr;
ID3D11RenderTargetView* g_rtv = nullptr;
UINT g_pending_w = 0;
UINT g_pending_h = 0;

const wchar_t* kWindowClass = L"GodAmmoVIOverlayClass";

void cleanup_rtv() {
    if (g_rtv) {
        g_rtv->Release();
        g_rtv = nullptr;
    }
}

void create_rtv() {
    cleanup_rtv();
    if (!g_swapchain || !g_device) return;
    ID3D11Texture2D* back_buffer = nullptr;
    if (SUCCEEDED(g_swapchain->GetBuffer(0, IID_PPV_ARGS(&back_buffer))) && back_buffer) {
        g_device->CreateRenderTargetView(back_buffer, nullptr, &g_rtv);
        back_buffer->Release();
    }
}

bool create_d3d(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got{};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
        D3D11_SDK_VERSION, &sd, &g_swapchain, &g_device, &got, &g_ctx);
    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2,
            D3D11_SDK_VERSION, &sd, &g_swapchain, &g_device, &got, &g_ctx);
    }
    if (FAILED(hr)) return false;

    create_rtv();
    return g_rtv != nullptr;
}

void cleanup_d3d() {
    cleanup_rtv();
    if (g_swapchain) { g_swapchain->Release(); g_swapchain = nullptr; }
    if (g_ctx) { g_ctx->Release(); g_ctx = nullptr; }
    if (g_device) { g_device->Release(); g_device = nullptr; }
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (!g_click_through.load(std::memory_order_relaxed) && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;
    switch (msg) {
        case WM_NCHITTEST:
            if (g_click_through.load(std::memory_order_relaxed)) return HTTRANSPARENT;
            break;
        case WM_SIZE:
            if (g_device && wp != SIZE_MINIMIZED) {
                g_pending_w = LOWORD(lp);
                g_pending_h = HIWORD(lp);
            }
            return 0;
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU) return 0;
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

struct FindWndCtx {
    DWORD pid = 0;
    HWND best = nullptr;
    LONG best_area = 0;
};

BOOL CALLBACK enum_game_windows(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<FindWndCtx*>(lp);
    if (hwnd == g_overlay_hwnd) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->pid) return TRUE;
    if (!IsWindowVisible(hwnd)) return TRUE;

    RECT cr{};
    if (!GetClientRect(hwnd, &cr)) return TRUE;
    const LONG w = cr.right - cr.left;
    const LONG h = cr.bottom - cr.top;
    if (w < 320 || h < 200) return TRUE;
    const LONG area = w * h;
    if (area > ctx->best_area) {
        ctx->best_area = area;
        ctx->best = hwnd;
    }
    return TRUE;
}

HWND find_host_game_window() {
    FindWndCtx ctx{};
    ctx.pid = GetCurrentProcessId();
    EnumWindows(enum_game_windows, reinterpret_cast<LPARAM>(&ctx));
    return ctx.best;
}

void set_click_through(HWND hwnd, bool click_through) {
    g_click_through.store(click_through, std::memory_order_relaxed);
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    // WS_EX_LAYERED is mandatory on Windows 10/11 for WS_EX_TRANSPARENT to actually pass mouse clicks through.
    ex |= WS_EX_LAYERED;
    if (click_through) {
        ex |= (WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
    } else {
        ex &= ~(WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
    }
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void apply_theme() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 10.0f;
    s.ChildRounding = 8.0f;
    s.FrameRounding = 6.0f;
    s.GrabRounding = 6.0f;
    s.PopupRounding = 6.0f;
    s.ScrollbarRounding = 6.0f;
    s.WindowPadding = ImVec2(14.0f, 12.0f);
    s.FramePadding = ImVec2(10.0f, 6.0f);
    s.ItemSpacing = ImVec2(8.0f, 7.0f);
    s.WindowBorderSize = 1.5f;
    s.ChildBorderSize = 1.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = ImVec4(0.06f, 0.08f, 0.10f, 0.94f);
    c[ImGuiCol_ChildBg]          = ImVec4(0.09f, 0.12f, 0.15f, 0.85f);
    c[ImGuiCol_PopupBg]          = ImVec4(0.08f, 0.10f, 0.13f, 0.96f);
    c[ImGuiCol_Border]           = ImVec4(0.18f, 0.90f, 0.65f, 0.58f);
    c[ImGuiCol_FrameBg]          = ImVec4(0.14f, 0.18f, 0.22f, 0.95f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.18f, 0.26f, 0.30f, 0.98f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.16f, 0.34f, 0.32f, 1.00f);
    c[ImGuiCol_TitleBg]          = ImVec4(0.06f, 0.10f, 0.11f, 0.98f);
    c[ImGuiCol_TitleBgActive]    = ImVec4(0.07f, 0.16f, 0.15f, 0.98f);
    c[ImGuiCol_CheckMark]        = ImVec4(0.18f, 0.95f, 0.66f, 1.00f);
    c[ImGuiCol_Button]           = ImVec4(0.14f, 0.20f, 0.24f, 0.96f);
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.14f, 0.58f, 0.45f, 0.92f);
    c[ImGuiCol_ButtonActive]     = ImVec4(0.18f, 0.82f, 0.58f, 1.00f);
    c[ImGuiCol_PlotHistogram]    = ImVec4(0.18f, 0.88f, 0.56f, 1.00f);
    c[ImGuiCol_Separator]        = ImVec4(0.18f, 0.90f, 0.65f, 0.28f);
    c[ImGuiCol_Text]             = ImVec4(0.95f, 0.97f, 0.98f, 1.00f);
    c[ImGuiCol_TextDisabled]     = ImVec4(0.55f, 0.62f, 0.68f, 1.00f);
}

void draw_status_hud_pill(const ModConfig& cfg, float screen_w) {
    if (!cfg.show_status_hud) return;
    if (!cfg.god_mode && !cfg.infinite_ammo && !cfg.infinite_clip) return;

    const bool ru = (static_cast<UiLanguage>(cfg.language) == UiLanguage::Russian);

    ImGui::SetNextWindowPos(ImVec2(screen_w - 22.0f, 20.0f), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.78f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 6.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.18f, 0.90f, 0.65f, 0.72f));

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                   ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("##GodAmmoStatusPill", nullptr, flags)) {
        bool first = true;
        auto chip = [&](const char* text, const ImVec4& col) {
            if (!first) {
                ImGui::SameLine();
                ImGui::TextDisabled("|");
                ImGui::SameLine();
            }
            ImGui::TextColored(col, "%s", text);
            first = false;
        };
        if (cfg.god_mode)      chip(ru ? "ГОД МОД" : "GOD MODE", ImVec4(0.20f, 0.95f, 0.62f, 1.0f));
        if (cfg.infinite_ammo) chip(ru ? "ПАТРОНЫ ∞" : "INF AMMO", ImVec4(1.00f, 0.74f, 0.24f, 1.0f));
        if (cfg.infinite_clip) chip(ru ? "БЕЗ ПЕРЕЗ." : "NO RELOAD", ImVec4(0.32f, 0.80f, 1.00f, 1.0f));
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void draw_menu(ModConfig& cfg, bool& dirty, bool& menu_open) {
    const bool ru = (static_cast<UiLanguage>(cfg.language) == UiLanguage::Russian);
    const auto& tel = telemetry();

    ImGui::SetNextWindowSize(ImVec2(430.0f, 470.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(36.0f, 48.0f), ImGuiCond_FirstUseEver);

    const char* title = ru ? "GodAmmo VI  —  Бессмертие и патроны###GodAmmoMenu"
                           : "GodAmmo VI  —  God Mode & Infinite Ammo###GodAmmoMenu";
    if (!ImGui::Begin(title, &menu_open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }

    // Header status + language toggle + menu hotkey badge
    const bool ready = tel.hooks_ready.load(std::memory_order_relaxed);
    const bool ticks_ok = tel.script_tick_seen.load(std::memory_order_relaxed);
    const ImVec4 dot_col = (ready && ticks_ok) ? ImVec4(0.20f, 0.94f, 0.56f, 1.0f)
                         : ready               ? ImVec4(0.35f, 0.80f, 1.00f, 1.0f)
                                               : ImVec4(1.00f, 0.68f, 0.18f, 1.0f);
    ImGui::TextColored(dot_col, "●");
    ImGui::SameLine();
    ImGui::TextUnformatted(get_status_message().c_str());

    ImGui::SameLine(ImGui::GetWindowWidth() - 92.0f);
    if (ImGui::SmallButton(ru ? "EN" : "RU")) {
        cfg.language = ru ? static_cast<int>(UiLanguage::English) : static_cast<int>(UiLanguage::Russian);
        dirty = true;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("[%s]", vk_name(cfg.hotkey_menu).c_str());

    ImGui::Separator();

    // Live health bar
    const bool pvalid = tel.player_valid.load(std::memory_order_relaxed);
    const bool pdead = tel.player_dead.load(std::memory_order_relaxed);
    const int hp = tel.health.load(std::memory_order_relaxed);
    const int max_hp = tel.max_health.load(std::memory_order_relaxed);
    if (pvalid && max_hp > 0) {
        const float frac = std::clamp(static_cast<float>(hp) / static_cast<float>(max_hp), 0.0f, 1.0f);
        char overlay_txt[64]{};
        if (pdead) {
            std::snprintf(overlay_txt, sizeof(overlay_txt), ru ? "Мёртв" : "Dead");
        } else {
            std::snprintf(overlay_txt, sizeof(overlay_txt), "HP: %d / %d", hp, max_hp);
        }
        const ImVec4 bar_col = cfg.god_mode ? ImVec4(0.18f, 0.94f, 0.62f, 0.95f)
                             : (frac < 0.35f) ? ImVec4(0.96f, 0.32f, 0.28f, 0.95f)
                                              : ImVec4(0.24f, 0.80f, 0.44f, 0.95f);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, bar_col);
        ImGui::ProgressBar(frac, ImVec2(-1.0f, 20.0f), overlay_txt);
        ImGui::PopStyleColor();
    } else {
        ImGui::TextDisabled(ru ? "Ожидание персонажа в игровом мире..." : "Waiting for active player ped...");
    }

    ImGui::Spacing();

    // Separate Section 1: God Mode (HP / Invincibility)
    ImGui::BeginChild("##GodCard", ImVec2(400.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(ImVec4(0.22f, 0.95f, 0.65f, 1.0f),
                       ru ? "БЕССМЕРТИЕ / ХП (ОТДЕЛЬНАЯ ФУНКЦИЯ)" : "GOD MODE / HP (SEPARATE FEATURE)");
    std::string god_label = (ru ? "Год мод (Бессмертие)  [" : "God Mode (Invincible)  [") +
                            vk_name(cfg.hotkey_god) + "]";
    if (ImGui::Checkbox(god_label.c_str(), &cfg.god_mode)) {
        dirty = true;
    }
    if (ImGui::Checkbox(ru ? "Держать HP на 100% (пока жив)" : "Keep HP locked at 100% (while alive)", &cfg.keep_hp_full)) {
        dirty = true;
    }
    std::string heal_label = (ru ? "Восстановить HP и показатели  [" : "Heal & Restore Vitals  [") +
                             vk_name(cfg.hotkey_heal) + "]";
    if (ImGui::Button(heal_label.c_str(), ImVec2(-1.0f, 0.0f))) {
        request_heal_now();
    }
    ImGui::EndChild();

    ImGui::Spacing();

    // Separate Section 2: Infinite Ammo / No Reload
    ImGui::BeginChild("##AmmoCard", ImVec2(400.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(ImVec4(1.00f, 0.76f, 0.28f, 1.0f),
                       ru ? "ПАТРОНЫ (ОТДЕЛЬНАЯ ФУНКЦИЯ)" : "AMMO (SEPARATE FEATURE)");
    std::string ammo_label = (ru ? "Бесконечные патроны  [" : "Infinite Reserve Ammo  [") +
                             vk_name(cfg.hotkey_inf_ammo) + "]";
    if (ImGui::Checkbox(ammo_label.c_str(), &cfg.infinite_ammo)) {
        dirty = true;
    }
    std::string clip_label = (ru ? "Без перезарядки (магазин)  [" : "No Reload (Infinite Clip)  [") +
                             vk_name(cfg.hotkey_inf_clip) + "]";
    if (ImGui::Checkbox(clip_label.c_str(), &cfg.infinite_clip)) {
        dirty = true;
    }
    std::string refill_label = (ru ? "Пополнить текущее оружие  [" : "Refill Current Weapon  [") +
                               vk_name(cfg.hotkey_refill) + "]";
    if (ImGui::Button(refill_label.c_str(), ImVec2(-1.0f, 0.0f))) {
        request_refill_ammo_now();
    }
    ImGui::EndChild();

    ImGui::Spacing();
    ImGui::Separator();

    // Action row
    if (ImGui::Button(ru ? "Сохранить" : "Save Config")) {
        if (save_config_file(hooks::config_path(), cfg)) {
            hooks::log_line("Saved config to %s", hooks::config_path().c_str());
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(ru ? "Выключить всё" : "Disable All")) {
        cfg.god_mode = false;
        cfg.infinite_ammo = false;
        cfg.infinite_clip = false;
        dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Checkbox(ru ? "HUD" : "HUD", &cfg.show_status_hud)) {
        dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Checkbox(ru ? "Лог" : "Diag", &cfg.show_diagnostics)) {
        dirty = true;
    }

    if (cfg.show_diagnostics) {
        ImGui::BeginChild("##DiagBox", ImVec2(400.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        ImGui::Text("Image: %s | Ticks: %llu | Script: %s",
                    tel.image_found.load(std::memory_order_relaxed) ? "OK" : "WAIT",
                    static_cast<unsigned long long>(tel.ticks_processed.load(std::memory_order_relaxed)),
                    ticks_ok ? "LIVE" : "IDLE");
        ImGui::Text("Natives: %u/%u (stubs scanned: %u)",
                    tel.natives_found.load(std::memory_order_relaxed),
                    tel.natives_total.load(std::memory_order_relaxed),
                    tel.stubs_scanned.load(std::memory_order_relaxed));
        ImGui::Text("Applied: God=%d Ammo=%d Clip=%d | Wpn=0x%08X",
                    tel.god_applied.load(std::memory_order_relaxed) ? 1 : 0,
                    tel.inf_ammo_applied.load(std::memory_order_relaxed) ? 1 : 0,
                    tel.inf_clip_applied.load(std::memory_order_relaxed) ? 1 : 0,
                    tel.current_weapon_hash.load(std::memory_order_relaxed));
        ImGui::EndChild();
    }

    ImGui::End();
}

bool edge_pressed(int vk, bool& prev, bool allowed) noexcept {
    if (vk <= 0 || vk > 255) {
        prev = false;
        return false;
    }
    const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    const bool triggered = allowed && down && !prev;
    prev = down;
    return triggered;
}

} // namespace

void request_stop() noexcept {
    g_stop.store(true, std::memory_order_release);
}

void run_loop() {
    g_stop.store(false, std::memory_order_release);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
        kWindowClass,
        L"GodAmmoVI",
        WS_POPUP,
        0, 0, 1280, 720,
        nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) {
        hooks::log_line("Overlay window creation failed (%lu)", GetLastError());
        UnregisterClassW(kWindowClass, wc.hInstance);
        return;
    }
    g_overlay_hwnd = hwnd;

    SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
    const MARGINS margins = {-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    if (!create_d3d(hwnd)) {
        hooks::log_line("Overlay D3D11 init failed");
        DestroyWindow(hwnd);
        g_overlay_hwnd = nullptr;
        UnregisterClassW(kWindowClass, wc.hInstance);
        return;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    const char* font_path = "C:\\Windows\\Fonts\\segoeui.ttf";
    if (GetFileAttributesA(font_path) != INVALID_FILE_ATTRIBUTES) {
        io.Fonts->AddFontFromFileTTF(font_path, 16.0f, nullptr, io.Fonts->GetGlyphRangesCyrillic());
    } else {
        io.Fonts->AddFontDefault();
    }

    apply_theme();
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_device, g_ctx);

    // Stay completely hidden until the game window is focused and content needs to be drawn.
    ShowWindow(hwnd, SW_HIDE);

    bool menu_open = false;
    bool prev_menu = false;
    bool prev_esc = false;
    bool prev_god = false;
    bool prev_ammo = false;
    bool prev_clip = false;
    bool prev_heal = false;
    bool prev_refill = false;

    bool dirty = false;
    ULONGLONG last_dirty_ms = 0;
    HWND last_game_hwnd = nullptr;
    RECT last_rect{};
    bool window_shown = false;
    bool menu_shown = false;

    ModConfig cfg = get_active_config();
    MSG msg{};

    while (!g_stop.load(std::memory_order_acquire)) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                g_stop.store(true, std::memory_order_release);
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (g_stop.load(std::memory_order_acquire)) break;

        HWND game_hwnd = find_host_game_window();
        if (game_hwnd) last_game_hwnd = game_hwnd;

        const HWND fg = GetForegroundWindow();
        const bool host_focused = game_hwnd && !IsIconic(game_hwnd) && (fg == game_hwnd || fg == hwnd);

        // Edge-triggered independent hotkeys (active only when game or overlay is focused).
        bool want_toggle_menu = edge_pressed(cfg.hotkey_menu, prev_menu, host_focused);
        if (edge_pressed(VK_ESCAPE, prev_esc, menu_open && fg == hwnd)) {
            want_toggle_menu = true;
        }
        if (edge_pressed(cfg.hotkey_god, prev_god, host_focused)) {
            cfg.god_mode = !cfg.god_mode;
            dirty = true;
            hooks::log_line("Hotkey %s -> God Mode %s", vk_name(cfg.hotkey_god).c_str(), cfg.god_mode ? "ON" : "OFF");
        }
        if (edge_pressed(cfg.hotkey_inf_ammo, prev_ammo, host_focused)) {
            cfg.infinite_ammo = !cfg.infinite_ammo;
            dirty = true;
            hooks::log_line("Hotkey %s -> Infinite Ammo %s", vk_name(cfg.hotkey_inf_ammo).c_str(), cfg.infinite_ammo ? "ON" : "OFF");
        }
        if (edge_pressed(cfg.hotkey_inf_clip, prev_clip, host_focused)) {
            cfg.infinite_clip = !cfg.infinite_clip;
            dirty = true;
            hooks::log_line("Hotkey %s -> No Reload %s", vk_name(cfg.hotkey_inf_clip).c_str(), cfg.infinite_clip ? "ON" : "OFF");
        }
        if (edge_pressed(cfg.hotkey_heal, prev_heal, host_focused)) {
            request_heal_now();
            hooks::log_line("Hotkey %s -> Heal & Restore Vitals requested", vk_name(cfg.hotkey_heal).c_str());
        }
        if (edge_pressed(cfg.hotkey_refill, prev_refill, host_focused)) {
            request_refill_ammo_now();
            hooks::log_line("Hotkey %s -> Refill Current Weapon requested", vk_name(cfg.hotkey_refill).c_str());
        }

        const bool prev_open = menu_open;
        if (want_toggle_menu) {
            menu_open = !menu_open;
        }

        // Track game window geometry cleanly (windowed & borderless fullscreen).
        if (game_hwnd && !IsIconic(game_hwnd)) {
            RECT cr{};
            POINT tl{0, 0};
            if (GetClientRect(game_hwnd, &cr) && ClientToScreen(game_hwnd, &tl)) {
                RECT wr{tl.x, tl.y, tl.x + cr.right, tl.y + cr.bottom};
                if (wr.left != last_rect.left || wr.top != last_rect.top ||
                    wr.right != last_rect.right || wr.bottom != last_rect.bottom) {
                    last_rect = wr;
                    SetWindowPos(hwnd, HWND_TOPMOST, wr.left, wr.top,
                                 std::max<LONG>(100, wr.right - wr.left),
                                 std::max<LONG>(100, wr.bottom - wr.top),
                                 SWP_NOACTIVATE);
                }
            }
        }

        if (g_pending_w != 0 && g_pending_h != 0) {
            cleanup_rtv();
            g_swapchain->ResizeBuffers(0, g_pending_w, g_pending_h, DXGI_FORMAT_UNKNOWN, 0);
            g_pending_w = 0;
            g_pending_h = 0;
            create_rtv();
        }

        // Push config updates immediately & debounce disk save (500 ms).
        if (dirty) {
            set_active_config(cfg);
            const ULONGLONG now = GetTickCount64();
            if (last_dirty_ms == 0) {
                last_dirty_ms = now;
            } else if (now - last_dirty_ms >= 500) {
                save_config_file(hooks::config_path(), cfg);
                last_dirty_ms = 0;
                dirty = false;
            }
        }

        const bool show_pill = host_focused && cfg.show_status_hud &&
                               (cfg.god_mode || cfg.infinite_ammo || cfg.infinite_clip);
        const bool show_menu = host_focused && menu_open;
        const bool has_content = show_menu || show_pill;

        // Completely hide the overlay window when unfocused or idle so it can never swallow clicks.
        if (!has_content) {
            if (menu_shown || !g_click_through.load(std::memory_order_relaxed)) {
                set_click_through(hwnd, true);
                menu_shown = false;
            }
            if (window_shown) {
                ShowWindow(hwnd, SW_HIDE);
                window_shown = false;
            }
            if (prev_open && !menu_open && fg == hwnd && last_game_hwnd && IsWindow(last_game_hwnd)) {
                SetForegroundWindow(last_game_hwnd);
            }
            Sleep(16);
            continue;
        }

        if (show_menu != menu_shown) {
            menu_shown = show_menu;
            if (show_menu) {
                set_click_through(hwnd, false);
                ShowWindow(hwnd, SW_SHOW);
                SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                SetForegroundWindow(hwnd);
                window_shown = true;
            } else {
                set_click_through(hwnd, true);
                if (prev_open && !menu_open && last_game_hwnd && IsWindow(last_game_hwnd)) {
                    SetForegroundWindow(last_game_hwnd);
                }
            }
        } else if (!window_shown) {
            set_click_through(hwnd, !show_menu);
            ShowWindow(hwnd, show_menu ? SW_SHOW : SW_SHOWNOACTIVATE);
            window_shown = true;
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        io.MouseDrawCursor = show_menu;

        if (show_pill) {
            draw_status_hud_pill(cfg, io.DisplaySize.x);
        }
        if (show_menu) {
            const bool open_before = menu_open;
            draw_menu(cfg, dirty, menu_open);
            if (open_before && !menu_open) {
                menu_shown = false;
                set_click_through(hwnd, true);
                if (!show_pill) {
                    ShowWindow(hwnd, SW_HIDE);
                    window_shown = false;
                }
                if (last_game_hwnd && IsWindow(last_game_hwnd)) {
                    SetForegroundWindow(last_game_hwnd);
                }
            }
        }

        ImGui::Render();
        const float clear_col[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_ctx->ClearRenderTargetView(g_rtv, clear_col);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_swapchain->Present(1, 0);
    }

    if (dirty) {
        save_config_file(hooks::config_path(), cfg);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    cleanup_d3d();
    DestroyWindow(hwnd);
    g_overlay_hwnd = nullptr;
    UnregisterClassW(kWindowClass, wc.hInstance);
}

} // namespace godammo::overlay
