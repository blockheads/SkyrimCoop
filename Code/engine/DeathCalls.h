#pragma once

#include <Structs/ActionEvent.h>

struct Actor;

// Our deaths of engine actors (future hooks/death).
namespace DeathCalls
{
void Kill(Actor& aActor) noexcept;
// A copy's kill as its owner's went: KillImpl performs the owner's death action (true if taken).
bool KillWithDeathAction(Actor& aActor, const ActionEvent& acAction) noexcept;
// A copy on its owner's stream dies with its owner: KillImpl's effects (37896: life state, death items, its
// drops), its own death action refused as any action of a copy's: the death's clip is its stream's.
void KillBesideGraph(Actor& aActor, const ActionEvent& acAction) noexcept;
} // namespace DeathCalls
