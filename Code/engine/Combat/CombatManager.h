#pragma once

#include <cstddef>
#include <cstdint>

struct Actor;
struct CombatGroup;

// CommonLibSSE-NG CombatManager: every combat group of this game. Only handed to the engine's group primitives.
struct CombatManager
{
    [[nodiscard]] static CombatManager* Get() noexcept; // 405246
    // 46899: a new empty group in the array (its id the slot it took), as 46873 makes one. Under StartCombat's lock.
    [[nodiscard]] CombatGroup* NewGroup() noexcept;
    // 46877: an actor's lowest stealth points over its combat groups (the eye in combat, 40593).
    [[nodiscard]] float GetLowestStealthPoints(Actor* apActor) noexcept;

    // NiTPrimitiveArray<CombatGroup*> combatGroups: slots up to groupsUsed, empty ones null. The combat job grows it
    // without a lock (46899): read only there, as 41261 does (combat-targets.md).
    void* groupsVtable;
    CombatGroup** groups;
    uint16_t groupsCapacity;
    uint16_t groupsUsed; // firstFreeEntry, 41261's bound
};

static_assert(offsetof(CombatManager, groups) == 0x08);
static_assert(offsetof(CombatManager, groupsUsed) == 0x12);
