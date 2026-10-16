#pragma once

// Generic item inventory and weapon-slot switching (ADR 0064). Engine-owned gameplay state with
// no input, renderer, physics or FPS dependency. Item definitions are supplied by the caller
// (later from `.fpsitem` assets); pickups, drops and weapon switching all operate on this model so
// any game genre can reuse it. Input bindings (number keys, wheel, gamepad) call the request
// functions below.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fps::gameplay {

struct ItemDefinition {
    std::string id;
    std::string displayName;
    std::uint32_t maxStack = 1;
    // Weapon items occupy a weapon slot bucket (1..9). 0 means the item is not a weapon.
    std::uint32_t weaponSlot = 0;
    float equipSeconds = 0.35f;   // time to bring the weapon up once selected
    float holsterSeconds = 0.25f; // time to lower the current weapon before a switch
};

struct ItemStack {
    std::string itemId;
    std::uint32_t count = 0;
};

enum class WeaponSwitchPhase : std::uint8_t { Idle, Holstering, Equipping };

struct WeaponSwitchEvent {
    enum class Kind : std::uint8_t { Holstered, Equipped };
    Kind kind = Kind::Equipped;
    std::string itemId;
};

class Inventory {
  public:
    // Fixed slot capacity; a stack occupies one slot. Capacity must be at least 1.
    explicit Inventory(std::uint32_t slotCapacity = 20);

    // Registers or replaces an item definition. Returns false for empty ids, maxStack 0,
    // non-finite or negative timings, or weapon slots outside 0..9.
    bool registerItem(ItemDefinition definition);
    const ItemDefinition *findItem(const std::string &id) const;

    // Adds up to `count` of an item, filling existing stacks first, then free slots. Returns the
    // number that did not fit. Unknown item ids add nothing and return `count`.
    std::uint32_t add(const std::string &id, std::uint32_t count = 1);
    // Removes up to `count`; returns false (and removes nothing) if fewer are held.
    bool remove(const std::string &id, std::uint32_t count = 1);
    // Drops `count` from a slot index; returns the dropped stack (empty when the slot is empty).
    ItemStack drop(std::uint32_t slotIndex, std::uint32_t count);

    std::uint32_t countOf(const std::string &id) const;
    const std::vector<std::optional<ItemStack>> &slots() const {
        return m_slots;
    }
    std::uint32_t slotCapacity() const {
        return static_cast<std::uint32_t>(m_slots.size());
    }

    // Weapon switching. Requests are ignored while the request target is already equipped or
    // not held. A request during an active switch retargets the switch.
    // selectWeaponSlot(bucket) picks the first held weapon in that bucket.
    bool selectWeaponSlot(std::uint32_t bucket);
    // Cycles through held weapons in slot-bucket then slot-index order. direction is +1 or -1.
    bool cycleWeapon(int direction);
    // Advances holster/equip timers. Returns the completed transitions.
    std::vector<WeaponSwitchEvent> update(float deltaSeconds);

    const std::optional<std::string> &equippedItem() const {
        return m_equipped;
    }
    WeaponSwitchPhase switchPhase() const {
        return m_phase;
    }
    // Seconds left in the running holster or equip transition (0 when idle), for presentation.
    float switchSecondsRemaining() const {
        return m_phase == WeaponSwitchPhase::Idle ? 0.f : (m_timer > 0 ? m_timer : 0.f);
    }
    // True when the equipped weapon can fire: no holster or equip transition is running.
    bool weaponReady() const {
        return m_equipped && m_phase == WeaponSwitchPhase::Idle;
    }

  private:
    std::vector<ItemDefinition> m_items;
    std::vector<std::optional<ItemStack>> m_slots;
    std::optional<std::string> m_equipped;
    std::optional<std::string> m_pending;
    WeaponSwitchPhase m_phase = WeaponSwitchPhase::Idle;
    float m_timer = 0;

    // Lists held weapons ordered by (bucket, registration order).
    std::vector<std::string> heldWeapons() const;
    bool heldWeapon(const std::string &id) const;
    bool beginSwitch(const std::string &target);
    // Clears or re-targets the weapon in hand when its stack was removed or dropped.
    void reconcileEquipped();
};

} // namespace fps::gameplay
