# GodAmmo VI

[![License: MIT](https://img.shields.io/badge/License-MIT-emerald.svg)](LICENSE)
[![Build](https://github.com/rxrevrxrev-maker/GodAmmoVI/actions/workflows/build.yml/badge.svg)](https://github.com/rxrevrxrev-maker/GodAmmoVI/actions/workflows/build.yml)
[![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11%20x64-blue.svg)](#requirements)

**Standalone native DLL mod for Grand Theft Auto VI (Xbox Series build `1.0.2.1` on PC via VODKA) with independent God Mode (infinite HP / invincibility), Infinite Reserve Ammo, and No Reload (infinite clip).**

> *Русская инструкция:* [README.ru.md](README.ru.md)

---

## Features

- **Separate God Mode (`F6`)** — completely independent toggle using GTA VI's native `SET_ENTITY_INVINCIBLE`, `SET_ENTITY_CAN_BE_DAMAGED`, and `SET_PLAYER_INVINCIBLE`, plus optional live HP lock at 100% while alive. Cleanly restores damageability when turned off.
- **Separate Infinite Reserve Ammo (`F7`)** — completely independent toggle via `WEAPON::_SET_PED_INFINITE_AMMO_ALL`. Refills your current weapon once on toggle ON and on character switch (Jason ↔ Lucia).
- **Separate No Reload / Infinite Clip (`F8`)** — completely independent toggle via `WEAPON::_SET_PED_INFINITE_AMMO_CLIP`.
- **One-shot Heal & Restore Vitals (`F9`)** — refills HP to max and restores all 6 ped vital meters.
- **One-shot Refill Current Weapon (`F10`)** — immediately tops up ammo in the weapon you are holding.
- **Live In-Game Menu (`F5`)** — clean Dear ImGui overlay with live health bar, EN / RU UI toggle, compact active-cheat HUD pill, auto-saved config (`GodAmmoVI.ini`), and diagnostics.
- **DLSS / Frame Generation & GPU safe** — external transparent D3D11 overlay with **zero hooks on `dxgi.dll` or `d3d12.dll`**. Safe alongside **BurnoutDriftVI.dll**, **DLSS Frame Generation / MFG**, **FSR**, **XeSS**, and **HDR**.
- **Dynamic `.pdata` native resolution & AOB scanning** — no hardcoded image base or hardcoded native RVAs. Walks the PE64 exception table to resolve all self-identifying GTA VI native stubs by their embedded 64-bit hashes and runs safely on the active script thread (`scrThread_interp`) with TLS validation and SEH guards.
- **Zero extra dependencies** — statically linked MSVC runtime (`/MT`). Drop `GodAmmoVI.dll` straight into VODKA's `mods\` folder (no ViceHook or VISE required).

---

## Controls (Default Hotkeys)

All hotkeys avoid `F1` (UnVItect), `F4` (ViceMenu), and `Right Shift` (BurnoutDriftVI), and can be changed in `GodAmmoVI.ini`:

| Action | Default Key | Independent? |
| --- | --- | --- |
| **Open / Close Menu** | **`F5`** *(or `Esc` to close)* | — |
| **God Mode (Invincible + HP Lock)** | **`F6`** | **Yes (separate)** |
| **Infinite Reserve Ammo** | **`F7`** | **Yes (separate)** |
| **No Reload (Infinite Clip)** | **`F8`** | **Yes (separate)** |
| **Heal & Restore Vitals** | **`F9`** | One-shot |
| **Refill Current Weapon** | **`F10`** | One-shot |

---

## Requirements

- **Windows 10 or 11 (x64)**
- **[VODKA](https://github.com/skuza-oss/vodka)** launcher/runtime (with native `mods\` loading enabled)
- **GTA VI Xbox Series build `1.0.2.1`** (`game_scarlett_master.exe`, `TimeDateStamp 0x6AF783D4`, `SizeOfImage 0x0B06D000`)

---

## Installation

1. Download **`GodAmmoVI.dll`** from the [Releases](../../releases) page.
2. Open the **VODKA** launcher → **Mods** tab → click **Open folder** (typically `%LOCALAPPDATA%\VODKA\mods\`).
3. Copy **`GodAmmoVI.dll`** into that `mods\` folder.
   ```text
   <VODKA folder>\
   ├── vodka.exe
   ├── vodka-launcher.exe
   └── mods\
       └── GodAmmoVI.dll
   ```
4. Click **Refresh** in VODKA's **Mods** tab, verify **`GodAmmoVI.dll`** is enabled, and launch the game.
5. Press **`F5`** for the menu, or directly press **`F6`** (God Mode), **`F7`** (Infinite Ammo), **`F8`** (No Reload).

To uninstall, close the game and delete `GodAmmoVI.dll` (and optionally `GodAmmoVI.ini` / `GodAmmoVI.log`).

---

## Configuration & Logs

Settings auto-save to **`GodAmmoVI.ini`** beside `GodAmmoVI.dll` (or `%LOCALAPPDATA%\GodAmmoVI\GodAmmoVI.ini` if `mods\` is read-only).

Diagnostics are written to **`GodAmmoVI.log`** in the same directory.

---

## Build from Source

Requires **Visual Studio 2022 Build Tools** (C++ x64 + Windows SDK) and **CMake 3.20+**. Dear ImGui v1.91.9b (MIT) is vendored under `third_party/imgui/`.

```powershell
# Run from "x64 Native Tools Command Prompt for VS 2022" (or call vcvars64.bat)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure
```

Output binary: `build\GodAmmoVI.dll`  
Unit tests: `build\cheat_state_tests.exe`

---

## Disclaimer & Credits

- **No game files, game code, or copyrighted assets are included.** For offline single-player modding only.
- Dear ImGui (`third_party/imgui/`) is Copyright (c) Omar Cornut, MIT License.
- Compatible with [VODKA](https://github.com/skuza-oss/vodka).
- Native ABI and hash verification informed by open-source community research ([VISE](https://github.com/letilav0/VISE), [ViceHook](https://github.com/0x000NULL/vicehook)).

## License

Licensed under the [MIT License](LICENSE).
