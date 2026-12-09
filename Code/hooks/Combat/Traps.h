#pragma once

#include <Messages/CombatMessages.h>

struct Actor;
struct TESObjectREFR;

namespace Traps
{
// This game's actor takes the hit the host's script gave its copy there (Actor::DoTrap1 37509).
void TakeHit(Actor& aActor, const TESObjectREFR* apTrap, const Payloads::TrapHit& acHit) noexcept;
// On the host: a guest's contact with a trap, raised for its copy as the engine's own (TESTrapHitEvent).
void RaiseContact(TESObjectREFR& aTrap, Actor& aCopy, const Payloads::TrapContact& acContact) noexcept;
} // namespace Traps
