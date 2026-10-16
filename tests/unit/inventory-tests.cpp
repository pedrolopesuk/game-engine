#include "engine/gameplay/inventory.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b) {
    return std::fabs(a - b) < 1e-5f;
}

fps::gameplay::ItemDefinition item(std::string id, std::uint32_t maxStack, std::uint32_t bucket) {
    fps::gameplay::ItemDefinition definition;
    definition.id = std::move(id);
    definition.displayName = definition.id;
    definition.maxStack = maxStack;
    definition.weaponSlot = bucket;
    definition.equipSeconds = 0.4f;
    definition.holsterSeconds = 0.2f;
    return definition;
}

void testRegistration() {
    fps::gameplay::Inventory inventory(4);
    require(!inventory.registerItem(item("", 1, 0)), "empty item ids must be rejected");
    require(!inventory.registerItem(item("zero-stack", 0, 0)), "zero max stack must be rejected");
    require(!inventory.registerItem(item("bad-bucket", 1, 10)),
            "weapon buckets above 9 must be rejected");
    auto badTiming = item("bad-timing", 1, 1);
    badTiming.equipSeconds = -1;
    require(!inventory.registerItem(badTiming), "negative timings must be rejected");
    require(inventory.registerItem(item("rifle", 1, 1)), "valid items must register");
    auto replaced = item("rifle", 1, 2);
    require(inventory.registerItem(replaced) && inventory.findItem("rifle")->weaponSlot == 2,
            "re-registering an id must replace its definition");
}

void testStacking() {
    fps::gameplay::Inventory inventory(3);
    inventory.registerItem(item("ammo", 10, 0));
    require(inventory.add("ammo", 15) == 0, "15 ammo must fit in two stacks");
    require(inventory.countOf("ammo") == 15, "stacked count must total 15");
    require(inventory.add("ammo", 20) == 5,
            "overflow beyond slot capacity must be returned as leftover");
    require(inventory.countOf("ammo") == 30, "capacity-limited add must store what fits");
    require(inventory.add("unknown", 3) == 3, "unknown items must not be stored");
    require(inventory.remove("ammo", 12) && inventory.countOf("ammo") == 18,
            "removing across stacks must reduce the total");
    require(!inventory.remove("ammo", 100), "removing more than held must fail untouched");
    require(inventory.countOf("ammo") == 18, "failed removal must not change counts");
}

void testDrop() {
    fps::gameplay::Inventory inventory(2);
    inventory.registerItem(item("grenade", 4, 0));
    inventory.add("grenade", 3);
    const auto dropped = inventory.drop(0, 2);
    require(dropped.itemId == "grenade" && dropped.count == 2,
            "drop must return the dropped stack");
    require(inventory.countOf("grenade") == 1, "drop must reduce the slot");
    require(inventory.drop(0, 9).count == 1 && !inventory.slots()[0].has_value(),
            "drop beyond the stack must take what is there and empty the slot");
    require(inventory.drop(1, 1).count == 0, "dropping an empty slot must return nothing");
    require(inventory.drop(99, 1).count == 0, "out-of-range drops must return nothing");
}

void testWeaponSwitchTiming() {
    fps::gameplay::Inventory inventory(6);
    inventory.registerItem(item("pistol", 1, 1));
    inventory.registerItem(item("rifle", 1, 2));
    inventory.add("pistol");
    inventory.add("rifle");

    require(inventory.selectWeaponSlot(1), "a held weapon in bucket 1 must be selectable");
    require(inventory.switchPhase() == fps::gameplay::WeaponSwitchPhase::Equipping,
            "the first weapon must start equipping");
    require(!inventory.weaponReady(), "a weapon must not fire while equipping");
    auto events = inventory.update(0.3f);
    require(events.empty(), "equip must not complete before its timing elapses");
    events = inventory.update(0.2f);
    require(events.size() == 1 &&
                events[0].kind == fps::gameplay::WeaponSwitchEvent::Kind::Equipped &&
                events[0].itemId == "pistol",
            "equip must complete after equipSeconds with an Equipped event");
    require(inventory.weaponReady(), "the equipped weapon must be ready after equip");

    require(inventory.selectWeaponSlot(2), "switching to another bucket must start a switch");
    events = inventory.update(0.25f);
    require(events.size() == 1 &&
                events[0].kind == fps::gameplay::WeaponSwitchEvent::Kind::Holstered,
            "the old weapon must holster first");
    require(inventory.equippedItem() && *inventory.equippedItem() == "rifle",
            "the new weapon must be raised after the holster");
    require(!inventory.weaponReady(), "switch must not be ready mid-equip");
    events = inventory.update(0.5f);
    require(events.size() == 1 && events[0].itemId == "rifle", "the rifle must finish equipping");
    require(inventory.weaponReady(), "rifle must be ready after the switch");
    require(!inventory.selectWeaponSlot(2), "re-selecting the equipped weapon must be a no-op");
}

void testCycleAndWrap() {
    fps::gameplay::Inventory inventory(6);
    inventory.registerItem(item("a", 1, 1));
    inventory.registerItem(item("b", 1, 2));
    inventory.registerItem(item("c", 1, 3));
    inventory.add("a");
    inventory.add("b");
    inventory.add("c");
    require(inventory.cycleWeapon(1), "cycling with weapons held must start a switch");
    inventory.update(1.0f);
    require(inventory.equippedItem() && *inventory.equippedItem() == "a",
            "the first forward cycle from nothing equipped must pick the first weapon");
    inventory.cycleWeapon(-1);
    inventory.update(1.0f);
    require(*inventory.equippedItem() == "c", "reverse cycling must wrap to the last weapon");
    inventory.cycleWeapon(1);
    inventory.update(1.0f);
    require(*inventory.equippedItem() == "a", "forward cycling must wrap to the first weapon");
    require(!inventory.cycleWeapon(2), "invalid cycle directions must be rejected");
}

void testRetargetAndCancel() {
    fps::gameplay::Inventory inventory(6);
    inventory.registerItem(item("a", 1, 1));
    inventory.registerItem(item("b", 1, 2));
    inventory.registerItem(item("c", 1, 3));
    inventory.add("a");
    inventory.add("b");
    inventory.add("c");
    inventory.selectWeaponSlot(1);
    inventory.update(1.0f);

    inventory.selectWeaponSlot(2);
    inventory.update(0.1f);        // still holstering a
    inventory.selectWeaponSlot(3); // retarget before holster finishes
    inventory.update(0.2f);
    require(*inventory.equippedItem() == "c", "a retargeted switch must raise the latest target");

    inventory.update(1.0f);
    inventory.selectWeaponSlot(1);
    inventory.update(0.1f);
    inventory.selectWeaponSlot(3); // cancel the holster of c by requesting it again
    require(inventory.switchPhase() == fps::gameplay::WeaponSwitchPhase::Equipping,
            "re-requesting the equipped weapon during a holster must cancel it");
}

void testRemovingEquippedWeapon() {
    fps::gameplay::Inventory inventory(4);
    inventory.registerItem(item("a", 1, 1));
    inventory.registerItem(item("b", 1, 2));
    inventory.add("a");
    inventory.add("b");
    inventory.selectWeaponSlot(1);
    inventory.update(1.0f);
    inventory.selectWeaponSlot(2); // holstering a
    require(inventory.remove("a"), "removing a held weapon must succeed");
    require(!inventory.equippedItem() || *inventory.equippedItem() == "b",
            "removing the weapon in hand must not keep it equipped");
    inventory.update(1.0f);
    require(inventory.equippedItem() && *inventory.equippedItem() == "b" && inventory.weaponReady(),
            "the pending weapon must be raised when the one in hand is removed");

    inventory.remove("b");
    require(!inventory.equippedItem() &&
                inventory.switchPhase() == fps::gameplay::WeaponSwitchPhase::Idle,
            "removing the last weapon must leave nothing equipped and idle");
    require(!inventory.selectWeaponSlot(2), "missing weapons must not be selectable");
}

void testTimingsAreFinite() {
    fps::gameplay::Inventory inventory(2);
    inventory.registerItem(item("a", 1, 1));
    inventory.add("a");
    inventory.selectWeaponSlot(1);
    require(inventory.update(std::numeric_limits<float>::quiet_NaN()).empty(),
            "non-finite deltas must be ignored");
    require(inventory.update(-1).empty(), "negative deltas must be ignored");
    require(inventory.switchPhase() == fps::gameplay::WeaponSwitchPhase::Equipping,
            "ignored deltas must not advance the switch");
}

} // namespace

int main() {
    try {
        testRegistration();
        testStacking();
        testDrop();
        testWeaponSwitchTiming();
        testCycleAndWrap();
        testRetargetAndCancel();
        testRemovingEquippedWeapon();
        testTimingsAreFinite();
    } catch (const std::exception &error) {
        std::cerr << "inventory test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "inventory tests passed\n";
    return 0;
}
