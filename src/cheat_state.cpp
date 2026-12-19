#include "cheat_state.hpp"

namespace godammo {

void CheatController::reset() noexcept {
    last_ped_ = {};
    god_applied_ = false;
    inf_ammo_applied_ = false;
    inf_clip_applied_ = false;
}

TickActions CheatController::plan(const ModConfig& cfg, const TickSnapshot& snap) noexcept {
    TickActions out{};

    if (!snap.ped.valid() || !snap.exists) {
        return out;
    }

    const bool ped_changed = (snap.ped != last_ped_);
    last_ped_ = snap.ped;

    // 1. God Mode (completely independent from ammo toggles)
    if (cfg.god_mode) {
        out.set_god_on = true;
        god_applied_ = true;
        if (!snap.dead && cfg.keep_hp_full && snap.max_health > 0 &&
            snap.health > 0 && snap.health < snap.max_health) {
            out.restore_hp_to_max = true;
        }
    } else if (god_applied_) {
        out.set_god_off = true;
        god_applied_ = false;
    }

    // 2. Infinite Reserve Ammo (completely independent from God Mode & clip toggle)
    if (cfg.infinite_ammo) {
        if (!inf_ammo_applied_ || ped_changed) {
            out.refill_current_weapon = true;
        }
        out.set_inf_ammo_on = true;
        inf_ammo_applied_ = true;
    } else if (inf_ammo_applied_) {
        out.set_inf_ammo_off = true;
        inf_ammo_applied_ = false;
    }

    // 3. No Reload / Infinite Clip (completely independent from God Mode & reserve toggle)
    if (cfg.infinite_clip) {
        if (!inf_clip_applied_ || ped_changed) {
            out.refill_current_weapon = true;
        }
        out.set_inf_clip_on = true;
        inf_clip_applied_ = true;
    } else if (inf_clip_applied_) {
        out.set_inf_clip_off = true;
        inf_clip_applied_ = false;
    }

    // 4. One-shot manual actions
    if (snap.req_heal && !snap.dead) {
        if (snap.max_health > 0) {
            out.restore_hp_to_max = true;
        }
        out.restore_vitals = true;
    }
    if (snap.req_refill) {
        out.refill_current_weapon = true;
    }

    return out;
}

} // namespace godammo
