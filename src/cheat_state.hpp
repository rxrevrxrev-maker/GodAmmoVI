#pragma once

#include "config.hpp"

#include <cstdint>

namespace godammo {

struct PedGuid {
    uint64_t lo = 0;
    uint64_t hi = 0;

    bool valid() const noexcept { return lo != 0 || hi != 0; }
    bool operator==(const PedGuid& o) const noexcept { return lo == o.lo && hi == o.hi; }
    bool operator!=(const PedGuid& o) const noexcept { return !(*this == o); }
};

struct TickSnapshot {
    PedGuid ped{};
    bool exists = false;
    bool dead = false;
    int health = 0;
    int max_health = 0;
    bool req_heal = false;
    bool req_refill = false;
};

struct TickActions {
    // Independent God Mode actions (never touch ammo)
    bool set_god_on = false;
    bool set_god_off = false;
    bool restore_hp_to_max = false;
    bool restore_vitals = false;

    // Independent Infinite Ammo actions (never touch HP/god mode)
    bool set_inf_ammo_on = false;
    bool set_inf_ammo_off = false;

    // Independent No Reload / Infinite Clip actions (never touch HP/god mode)
    bool set_inf_clip_on = false;
    bool set_inf_clip_off = false;

    // One-shot / edge refill for current weapon
    bool refill_current_weapon = false;

    bool any() const noexcept {
        return set_god_on || set_god_off || restore_hp_to_max || restore_vitals ||
               set_inf_ammo_on || set_inf_ammo_off ||
               set_inf_clip_on || set_inf_clip_off ||
               refill_current_weapon;
    }
};

// Pure state machine that plans minimal, independent game-native calls per script tick.
// Ensures clean restoration on ON -> OFF edges and safe re-application on character swap.
class CheatController {
public:
    TickActions plan(const ModConfig& cfg, const TickSnapshot& snap) noexcept;

    bool god_applied() const noexcept { return god_applied_; }
    bool inf_ammo_applied() const noexcept { return inf_ammo_applied_; }
    bool inf_clip_applied() const noexcept { return inf_clip_applied_; }
    const PedGuid& last_ped() const noexcept { return last_ped_; }

    void reset() noexcept;

private:
    PedGuid last_ped_{};
    bool god_applied_ = false;
    bool inf_ammo_applied_ = false;
    bool inf_clip_applied_ = false;
};

} // namespace godammo
