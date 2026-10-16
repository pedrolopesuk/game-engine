#include "engine/gameplay/inventory.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace fps::gameplay {

namespace {

bool validTiming(float seconds) {
    return std::isfinite(seconds) && seconds >= 0;
}

} // namespace

Inventory::Inventory(std::uint32_t slotCapacity) : m_slots(slotCapacity > 0 ? slotCapacity : 1) {}

bool Inventory::registerItem(ItemDefinition definition) {
    if (definition.id.empty() || definition.maxStack == 0 || definition.weaponSlot > 9 ||
        !validTiming(definition.equipSeconds) || !validTiming(definition.holsterSeconds))
        return false;
    const auto existing =
        std::find_if(m_items.begin(), m_items.end(),
                     [&](const ItemDefinition &item) { return item.id == definition.id; });
    if (existing != m_items.end())
        *existing = std::move(definition);
    else
        m_items.push_back(std::move(definition));
    return true;
}

const ItemDefinition *Inventory::findItem(const std::string &id) const {
    const auto found = std::find_if(m_items.begin(), m_items.end(),
                                    [&](const ItemDefinition &item) { return item.id == id; });
    return found == m_items.end() ? nullptr : &*found;
}

std::uint32_t Inventory::add(const std::string &id, std::uint32_t count) {
    const auto *definition = findItem(id);
    if (!definition || count == 0)
        return count;
    std::uint32_t remaining = count;
    for (auto &slot : m_slots) {
        if (remaining == 0)
            break;
        if (slot && slot->itemId == id && slot->count < definition->maxStack) {
            const auto room = definition->maxStack - slot->count;
            const auto moved = std::min(room, remaining);
            slot->count += moved;
            remaining -= moved;
        }
    }
    for (auto &slot : m_slots) {
        if (remaining == 0)
            break;
        if (!slot) {
            const auto moved = std::min(definition->maxStack, remaining);
            slot = ItemStack{id, moved};
            remaining -= moved;
        }
    }
    return remaining;
}

std::uint32_t Inventory::countOf(const std::string &id) const {
    std::uint32_t total = 0;
    for (const auto &slot : m_slots)
        if (slot && slot->itemId == id)
            total += slot->count;
    return total;
}

bool Inventory::remove(const std::string &id, std::uint32_t count) {
    if (count == 0)
        return true;
    if (countOf(id) < count)
        return false;
    std::uint32_t remaining = count;
    for (auto &slot : m_slots) {
        if (remaining == 0)
            break;
        if (slot && slot->itemId == id) {
            const auto taken = std::min(slot->count, remaining);
            slot->count -= taken;
            remaining -= taken;
            if (slot->count == 0)
                slot.reset();
        }
    }
    reconcileEquipped();
    return true;
}

ItemStack Inventory::drop(std::uint32_t slotIndex, std::uint32_t count) {
    if (slotIndex >= m_slots.size() || !m_slots[slotIndex] || count == 0)
        return {};
    auto &slot = *m_slots[slotIndex];
    ItemStack dropped{slot.itemId, std::min(slot.count, count)};
    slot.count -= dropped.count;
    if (slot.count == 0)
        m_slots[slotIndex].reset();
    reconcileEquipped();
    return dropped;
}

void Inventory::reconcileEquipped() {
    if (m_equipped && !heldWeapon(*m_equipped)) {
        // The weapon in hand is gone: skip the holster and raise the pending weapon if held.
        m_equipped.reset();
        m_phase = WeaponSwitchPhase::Idle;
        m_timer = 0;
        if (m_pending && heldWeapon(*m_pending)) {
            m_equipped = *m_pending;
            m_phase = WeaponSwitchPhase::Equipping;
            m_timer = findItem(*m_equipped)->equipSeconds;
        }
        m_pending.reset();
    } else if (m_pending && !heldWeapon(*m_pending)) {
        m_pending.reset();
    }
}

bool Inventory::heldWeapon(const std::string &id) const {
    const auto *definition = findItem(id);
    return definition && definition->weaponSlot > 0 && countOf(id) > 0;
}

std::vector<std::string> Inventory::heldWeapons() const {
    std::vector<const ItemDefinition *> weapons;
    for (const auto &definition : m_items)
        if (heldWeapon(definition.id))
            weapons.push_back(&definition);
    // Stable sort keeps registration order within a bucket.
    std::stable_sort(weapons.begin(), weapons.end(),
                     [](const ItemDefinition *a, const ItemDefinition *b) {
                         return a->weaponSlot < b->weaponSlot;
                     });
    std::vector<std::string> ids;
    ids.reserve(weapons.size());
    for (const auto *definition : weapons)
        ids.push_back(definition->id);
    return ids;
}

bool Inventory::beginSwitch(const std::string &target) {
    if (!heldWeapon(target))
        return false;
    const auto *targetDefinition = findItem(target);
    if (m_phase == WeaponSwitchPhase::Idle) {
        if (m_equipped && *m_equipped == target)
            return false;
        if (m_equipped) {
            m_pending = target;
            m_phase = WeaponSwitchPhase::Holstering;
            m_timer = findItem(*m_equipped)->holsterSeconds;
        } else {
            m_equipped = target;
            m_phase = WeaponSwitchPhase::Equipping;
            m_timer = targetDefinition->equipSeconds;
        }
        return true;
    }
    if (m_phase == WeaponSwitchPhase::Holstering) {
        if (m_equipped && *m_equipped == target) {
            // Cancel the holster: the current weapon is raised again.
            m_pending.reset();
            m_phase = WeaponSwitchPhase::Equipping;
            m_timer = targetDefinition->equipSeconds;
        } else {
            m_pending = target;
        }
        return true;
    }
    // Equipping: the weapon being raised is lowered again toward the new target.
    if (m_equipped && *m_equipped == target)
        return false;
    m_pending = target;
    m_phase = WeaponSwitchPhase::Holstering;
    m_timer = findItem(*m_equipped)->holsterSeconds;
    return true;
}

bool Inventory::selectWeaponSlot(std::uint32_t bucket) {
    for (const auto &id : heldWeapons())
        if (findItem(id)->weaponSlot == bucket)
            return beginSwitch(id);
    return false;
}

bool Inventory::cycleWeapon(int direction) {
    if (direction != 1 && direction != -1)
        return false;
    const auto weapons = heldWeapons();
    if (weapons.empty())
        return false;
    const auto current = m_pending ? m_pending : m_equipped;
    const auto found =
        current ? std::find(weapons.begin(), weapons.end(), *current) : weapons.end();
    const auto count = static_cast<int>(weapons.size());
    int next = 0;
    if (found != weapons.end()) {
        const int index = static_cast<int>(found - weapons.begin());
        next = ((index + direction) % count + count) % count;
    } else {
        next = direction > 0 ? 0 : count - 1;
    }
    return beginSwitch(weapons[static_cast<std::size_t>(next)]);
}

std::vector<WeaponSwitchEvent> Inventory::update(float deltaSeconds) {
    std::vector<WeaponSwitchEvent> events;
    if (!std::isfinite(deltaSeconds) || deltaSeconds <= 0 || m_phase == WeaponSwitchPhase::Idle)
        return events;
    m_timer -= deltaSeconds;
    while (m_phase != WeaponSwitchPhase::Idle && m_timer <= 0) {
        const float carry = -m_timer;
        if (m_phase == WeaponSwitchPhase::Equipping) {
            events.push_back({WeaponSwitchEvent::Kind::Equipped, *m_equipped});
            m_phase = WeaponSwitchPhase::Idle;
            m_timer = 0;
            break;
        }
        // Holstering finished: the old weapon is away, raise the pending one if still held.
        events.push_back({WeaponSwitchEvent::Kind::Holstered, *m_equipped});
        m_equipped.reset();
        if (m_pending && heldWeapon(*m_pending)) {
            m_equipped = *m_pending;
            m_pending.reset();
            m_phase = WeaponSwitchPhase::Equipping;
            m_timer = findItem(*m_equipped)->equipSeconds - carry;
        } else {
            m_pending.reset();
            m_phase = WeaponSwitchPhase::Idle;
            m_timer = 0;
        }
    }
    return events;
}

} // namespace fps::gameplay
