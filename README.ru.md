# GodAmmo VI — Бессмертие и бесконечные патроны для GTA VI

[![License: MIT](https://img.shields.io/badge/License-MIT-emerald.svg)](LICENSE)
[![Build](https://github.com/rxrevrxrev-maker/GodAmmoVI/actions/workflows/build.yml/badge.svg)](https://github.com/rxrevrxrev-maker/GodAmmoVI/actions/workflows/build.yml)

**Автономный `.dll` мод для GTA VI (Xbox Series `1.0.2.1` на ПК через VODKA) с раздельными функциями: Год мод (бессмертие / бесконечное HP), Бесконечные патроны и Без перезарядки.**

> *English guide:* [README.md](README.md)

---

## Возможности

- **Год мод / Бессмертие (`F6`)** — полностью отдельная функция (`SET_ENTITY_INVINCIBLE`, `SET_ENTITY_CAN_BE_DAMAGED`, `SET_PLAYER_INVINCIBLE`) + удержание HP на 100% (пока персонаж жив). При выключении корректно возвращает получение урона.
- **Бесконечные патроны (`F7`)** — полностью отдельная функция (`WEAPON::_SET_PED_INFINITE_AMMO_ALL`). При включении и при смене персонажа (Джейсон ↔ Люсия) автоматически пополняет текущее оружие.
- **Без перезарядки / бесконечный магазин (`F8`)** — полностью отдельная функция (`WEAPON::_SET_PED_INFINITE_AMMO_CLIP`).
- **Восстановить HP и показатели (`F9`)** — мгновенное лечение и восстановление всех 6 шкал персонажа.
- **Пополнить текущее оружие (`F10`)** — мгновенное пополнение патронов в оружии в руках.
- **Удобное меню (`F5`)** — прозрачный внешний оверлей Dear ImGui (без хуков на `dxgi.dll` / `d3d12.dll`), совместим с **DLSS Frame Generation / MFG**, **FSR**, **XeSS**, **HDR** и **BurnoutDriftVI.dll**.
- **Динамический поиск нативов через `.pdata`** — без хардкода адресов, с проверкой TLS скрипт-потока (`scrThread_interp`) и защитой SEH.
- **Без лишних зависимостей** — статическая линковка `/MT`, ViceHook / VISE не требуются.

---

## Горячие клавиши

Клавиши не конфликтуют с `F1` (UnVItect), `F4` (ViceMenu) и `Right Shift` (BurnoutDriftVI). Их можно переназначить в `GodAmmoVI.ini`:

| Действие | Клавиша по умолчанию |
| --- | --- |
| **Открыть / закрыть меню** | **`F5`** *(или `Esc` для закрытия)* |
| **Год мод / Бессмертие (отдельно)** | **`F6`** |
| **Бесконечные патроны (отдельно)** | **`F7`** |
| **Без перезарядки (отдельно)** | **`F8`** |
| **Восстановить HP и показатели** | **`F9`** |
| **Пополнить текущее оружие** | **`F10`** |

---

## Установка

1. Скачайте **`GodAmmoVI.dll`** со страницы [Releases](../../releases).
2. Откройте **VODKA** → вкладка **Mods** → **Open folder** (обычно `%LOCALAPPDATA%\VODKA\mods\`).
3. Скопируйте **`GodAmmoVI.dll`** прямо в папку `mods\`.
4. Нажмите **Refresh** в VODKA, убедитесь, что мод включён, и запустите игру.
5. В игре нажмите **`F5`** для открытия меню или сразу **`F6`** / **`F7`** / **`F8`**.

Настройки сохраняются в `GodAmmoVI.ini`, лог пишется в `GodAmmoVI.log` рядом с DLL.

---

## Сборка из исходников

Требуются **Visual Studio 2022 Build Tools** (C++ x64) и **CMake 3.20+**:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure
```

Готовый файл: `build\GodAmmoVI.dll`.

## Лицензия

[MIT License](LICENSE). Без игровых файлов и защищённых ассетов; только для одиночной игры.
