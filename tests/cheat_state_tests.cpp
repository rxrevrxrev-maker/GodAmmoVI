#include "cheat_state.hpp"
#include "config.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* name) {
    if (cond) {
        g_passed++;
        std::printf("[PASS] %s\n", name);
    } else {
        g_failed++;
        std::printf("[FAIL] %s\n", name);
    }
}

void test_god_mode_independent_from_ammo() {
    godammo::CheatController ctl;
    godammo::ModConfig cfg{};
    cfg.god_mode = true;
    cfg.keep_hp_full = true;
    cfg.infinite_ammo = false;
    cfg.infinite_clip = false;

    godammo::TickSnapshot snap{};
    snap.ped = {0x1111, 0x2222};
    snap.exists = true;
    snap.dead = false;
    snap.health = 140;
    snap.max_health = 200;

    auto a = ctl.plan(cfg, snap);
    check(a.set_god_on && !a.set_god_off, "god mode turns on");
    check(a.restore_hp_to_max, "god mode restores lowered HP to max");
    check(!a.set_inf_ammo_on && !a.set_inf_ammo_off, "god mode does not touch reserve ammo");
    check(!a.set_inf_clip_on && !a.set_inf_clip_off, "god mode does not touch clip");
    check(!a.refill_current_weapon, "god mode does not trigger weapon refill");

    // Toggle OFF emits clean restore once, never again.
    cfg.god_mode = false;
    auto b = ctl.plan(cfg, snap);
    check(b.set_god_off && !b.set_god_on, "god mode off emits restore");
    check(!b.set_inf_ammo_off && !b.set_inf_clip_off, "god mode off leaves ammo untouched");

    auto c = ctl.plan(cfg, snap);
    check(!c.any(), "subsequent idle tick emits no actions");
}

void test_infinite_ammo_independent_from_god_and_clip() {
    godammo::CheatController ctl;
    godammo::ModConfig cfg{};
    cfg.god_mode = false;
    cfg.infinite_ammo = true;
    cfg.infinite_clip = false;

    godammo::TickSnapshot snap{};
    snap.ped = {0xAAAA, 0xBBBB};
    snap.exists = true;
    snap.health = 120;
    snap.max_health = 200;

    auto a = ctl.plan(cfg, snap);
    check(a.set_inf_ammo_on && a.refill_current_weapon, "inf ammo enables and refills on edge ON");
    check(!a.set_god_on && !a.restore_hp_to_max, "inf ammo does not touch god mode or HP");
    check(!a.set_inf_clip_on, "inf ammo does not touch no-reload clip flag");

    // Second tick keeps inf ammo ON without spamming refill every 50 ms.
    auto b = ctl.plan(cfg, snap);
    check(b.set_inf_ammo_on && !b.refill_current_weapon, "inf ammo steady tick avoids repeated refill");

    // Character swap (Jason -> Lucia) re-refills weapon once.
    snap.ped = {0xCCCC, 0xDDDD};
    auto c = ctl.plan(cfg, snap);
    check(c.set_inf_ammo_on && c.refill_current_weapon, "character swap triggers one-shot refill");

    // Toggle OFF emits clean disable.
    cfg.infinite_ammo = false;
    auto d = ctl.plan(cfg, snap);
    check(d.set_inf_ammo_off && !d.set_god_off && !d.set_inf_clip_off, "inf ammo off restores cleanly");
}

void test_no_reload_independent() {
    godammo::CheatController ctl;
    godammo::ModConfig cfg{};
    cfg.infinite_clip = true;

    godammo::TickSnapshot snap{};
    snap.ped = {1, 2};
    snap.exists = true;

    auto a = ctl.plan(cfg, snap);
    check(a.set_inf_clip_on && a.refill_current_weapon, "no reload turns on and refills once");
    check(!a.set_god_on && !a.set_inf_ammo_on, "no reload leaves god mode and reserve ammo off");

    auto b = ctl.plan(cfg, snap);
    check(b.set_inf_clip_on && !b.refill_current_weapon, "no reload steady tick does not spam refill");

    cfg.infinite_clip = false;
    auto c = ctl.plan(cfg, snap);
    check(c.set_inf_clip_off && !c.set_inf_clip_on, "no reload off restores cleanly");
}

void test_dead_ped_skips_hp_restore() {
    godammo::CheatController ctl;
    godammo::ModConfig cfg{};
    cfg.god_mode = true;
    cfg.keep_hp_full = true;

    godammo::TickSnapshot snap{};
    snap.ped = {5, 6};
    snap.exists = true;
    snap.dead = true;
    snap.health = 0;
    snap.max_health = 200;
    snap.req_heal = true;

    auto a = ctl.plan(cfg, snap);
    check(!a.restore_hp_to_max && !a.restore_vitals, "dead ped skips HP and vitals overwrite");
}

void test_manual_one_shots_and_invalid_ped() {
    godammo::CheatController ctl;
    godammo::ModConfig cfg{};

    godammo::TickSnapshot invalid{};
    invalid.ped = {0, 0};
    invalid.exists = false;
    invalid.req_heal = true;
    invalid.req_refill = true;
    check(!ctl.plan(cfg, invalid).any(), "invalid ped emits zero actions");

    godammo::TickSnapshot valid{};
    valid.ped = {9, 9};
    valid.exists = true;
    valid.health = 80;
    valid.max_health = 200;
    valid.req_heal = true;
    valid.req_refill = true;
    auto a = ctl.plan(cfg, valid);
    check(a.restore_hp_to_max && a.restore_vitals && a.refill_current_weapon, "manual heal & refill fire on valid ped");
    check(!a.set_god_on && !a.set_inf_ammo_on && !a.set_inf_clip_on, "one-shots do not flip persistent toggles");
}

void test_toggle_helpers_are_independent() {
    godammo::set_active_config(godammo::ModConfig{});
    check(godammo::toggle_god_mode() == true, "toggle_god_mode turns on");
    auto c1 = godammo::get_active_config();
    check(c1.god_mode && !c1.infinite_ammo && !c1.infinite_clip, "toggle_god_mode only flips god_mode");

    check(godammo::toggle_infinite_ammo() == true, "toggle_infinite_ammo turns on");
    auto c2 = godammo::get_active_config();
    check(c2.god_mode && c2.infinite_ammo && !c2.infinite_clip, "toggle_infinite_ammo only flips infinite_ammo");

    check(godammo::toggle_infinite_clip() == true, "toggle_infinite_clip turns on");
    check(godammo::toggle_god_mode() == false, "toggle_god_mode turns off independently");
    auto c3 = godammo::get_active_config();
    check(!c3.god_mode && c3.infinite_ammo && c3.infinite_clip, "turning off god_mode leaves ammo & clip ON");
}

void test_ini_roundtrip_and_vk_names() {
    godammo::ModConfig in{};
    in.god_mode = true;
    in.keep_hp_full = false;
    in.infinite_ammo = true;
    in.infinite_clip = true;
    in.language = static_cast<int>(godammo::UiLanguage::English);
    in.show_status_hud = false;
    in.show_diagnostics = true;
    in.hotkey_menu = 0x2D; // Insert
    in.hotkey_god = 0x76;  // F7
    in.hotkey_inf_ammo = 0x77; // F8
    in.hotkey_inf_clip = 0x78; // F9
    in.hotkey_heal = 0x79;     // F10
    in.hotkey_refill = 0x7A;   // F11

    const std::string path = "test_godammovi_roundtrip.ini";
    check(godammo::save_config_file(path, in), "save_config_file succeeds");

    godammo::ModConfig out{};
    check(godammo::load_config_file(path, out), "load_config_file succeeds");
    std::remove(path.c_str());

    check(out.god_mode == in.god_mode &&
          out.keep_hp_full == in.keep_hp_full &&
          out.infinite_ammo == in.infinite_ammo &&
          out.infinite_clip == in.infinite_clip &&
          out.language == in.language &&
          out.show_status_hud == in.show_status_hud &&
          out.show_diagnostics == in.show_diagnostics &&
          out.hotkey_menu == in.hotkey_menu &&
          out.hotkey_god == in.hotkey_god &&
          out.hotkey_inf_ammo == in.hotkey_inf_ammo &&
          out.hotkey_inf_clip == in.hotkey_inf_clip &&
          out.hotkey_heal == in.hotkey_heal &&
          out.hotkey_refill == in.hotkey_refill,
          "INI roundtrip preserves every field");

    check(godammo::vk_name(0x74) == "F5" && godammo::vk_name(0x2D) == "Insert", "vk_name formats keys");
}

} // namespace

int main() {
    test_god_mode_independent_from_ammo();
    test_infinite_ammo_independent_from_god_and_clip();
    test_no_reload_independent();
    test_dead_ped_skips_hp_restore();
    test_manual_one_shots_and_invalid_ped();
    test_toggle_helpers_are_independent();
    test_ini_roundtrip_and_vk_names();

    std::printf("\nTotal: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
