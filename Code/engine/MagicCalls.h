#pragma once

#include <Magic/MagicTarget.h>

struct Actor;
struct MagicItem;

// Our magic calls on engine objects (future hooks/magic). Each lives beside the hook it passes.
namespace MagicCalls
{
// Skyrim's own removal, past our hook: not sent (Actor.cpp, Actor::RemoveSpell 38717). False for no spell.
bool RemoveSpell(Actor& aActor, MagicItem* apSpell) noexcept;
// Skyrim's own add, past our hook (Magic/MagicTarget.cpp, 34526): the perk bonuses as given, and another player's
// cast judged as that player.
bool AddTarget(MagicTarget& aTarget, MagicTarget::AddTargetData& arData, bool aApplyHealPerkBonus, bool aApplyStaminaPerkBonus) noexcept;
// Whether the effect is sent: not a summon's, an invisibility's or a ward's.
bool ShouldSync(const MagicTarget::AddTargetData& acData);
// This game's player's own effects (night vision), never sent.
bool IsForbiddenEffect(const MagicTarget::AddTargetData& acData, Actor* apTarget);
} // namespace MagicCalls
