#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include <combat/IActorCombat.h>

// The copy contract for combat, without the engine (docs/re/systems/combat-targets.md, "A copy's combat"): a copy holds
// a real controller and group filled from its owner's fight; nothing on its own game decides one.
namespace CopyCombat
{
// Actor::StartCombat (38561) and the group primitives (46873 / 46874): a copy only through Hold, putting its owner's
// fight on it.
[[nodiscard]] constexpr bool MayStart(bool aCopy, bool aHolding) noexcept
{
    return !aCopy || aHolding;
}

// What a copy's controller needs to match its owner's fight.
enum class Step : uint8_t
{
    kNone,
    kStart, // a new group and controller (46873), the owner's group not here yet
    kStartEmpty, // the owner fights none of this game's actors: a group with no target (46899, then 46874)
    kJoin,  // the group another copy of the owner's group holds (46874)
    kStop,  // its owner left its group, or the controller holds another key (StopCombat 38566)
};

// Membership follows the owner's group (`aOwnerKey`, 0 none), not its combat state: 41240 lists a member out of
// combat too. A controller holding another key (a fight it had while this game's, a key change) is stopped first.
// A player's copy too: its controller holds its player's own group (the player has no controller of its own).
// 46873 refuses a null target (AddTarget 44704): an owner in combat whose targets are not here gets an empty group,
// its targets added as they arrive (an unloaded foe still holding a player in combat, combat-targets.md).
[[nodiscard]] constexpr Step Next(uint64_t aOwnerKey, uint64_t aHeldKey, bool aHasController, bool aOwnerGroupHere,
                                  bool aHasTarget, bool aOwnerInCombat) noexcept
{
    if (aHasController)
        return aOwnerKey && aHeldKey == aOwnerKey ? Step::kNone : Step::kStop;
    if (!aOwnerKey)
        return Step::kNone;
    if (aOwnerGroupHere)
        return Step::kJoin;
    if (aHasTarget)
        return Step::kStart;
    return aOwnerInCombat ? Step::kStartEmpty : Step::kNone;
}

// IsInCombat (38562) is a controller whose +0x43 is clear: set while its owner is out of combat, still in its group.
[[nodiscard]] constexpr bool Inactive(uint8_t aOwnerState) noexcept
{
    return aOwnerState == 0;
}

// UpdateCombat (38565) returns at once for a form flagged 0x200000 (0x1406C990F), before its 37273 tail.
[[nodiscard]] constexpr bool SkipsUpdate(uint32_t aFormFlags) noexcept
{
    return (aFormFlags & 0x200000) != 0;
}

// The owner's group's targets the copy's group lacks, and those it holds that the owner's group dropped.
struct TargetChanges
{
    std::vector<uint32_t> Add;
    std::vector<uint32_t> Remove;
};

[[nodiscard]] inline TargetChanges Diff(const std::vector<uint32_t>& acHeld, const std::vector<uint32_t>& acOwner)
{
    TargetChanges changes;
    for (const uint32_t cTarget : acOwner)
        if (cTarget && std::ranges::find(acHeld, cTarget) == acHeld.end())
            changes.Add.push_back(cTarget);
    for (const uint32_t cTarget : acHeld)
        if (std::ranges::find(acOwner, cTarget) == acOwner.end())
            changes.Remove.push_back(cTarget);
    return changes;
}

// A player is in combat while any group targets it (41238) but has its own only for an enemy it detects targeting it
// (41261): without one its copy holds the groups targeting it, under an id no group takes (combat-targets.md).
constexpr uint32_t kPlayerFoesGroup = 0xFFFFFFFF;

// A copy holding another player's foes is no foe of this game's player: its group targets that player's attackers, and
// counting it would hold both players in combat through each other.
[[nodiscard]] constexpr bool HoldsPlayerFoes(uint64_t aCopyKey) noexcept
{
    return aCopyKey && static_cast<uint32_t>(aCopyKey) == kPlayerFoesGroup;
}

[[nodiscard]] inline CombatGroupRead PlayerGroup(CombatGroupRead aOwn, std::vector<uint32_t> aFoes)
{
    if (aOwn.Exists || aFoes.empty())
        return aOwn;
    return {true, kPlayerFoesGroup, std::move(aFoes)};
}

// ShouldAttack (37534) in mode 0xFF counts "the target's group targets me" for a non-player only: a player's own group
// makes no NPC attack it. A player's copy holds that group, so it is asked in mode 0, the same test without that term
// or the knowledge cache (combat-targets.md, "A player's copy").
[[nodiscard]] constexpr uint8_t ShouldAttackMode(bool aPlayerCopy, uint8_t aMode) noexcept
{
    return aPlayerCopy && aMode == 0xFF ? 0 : aMode;
}

// GetCombatState (38556) reads 2 while the group's searchState (+0xD8) is set.
[[nodiscard]] constexpr uint32_t SearchState(uint8_t aOwnerState) noexcept
{
    return aOwnerState == 2 ? 1 : 0;
}
} // namespace CopyCombat
