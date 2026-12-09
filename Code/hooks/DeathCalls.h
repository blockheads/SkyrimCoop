#pragma once

#include <Structs/ActionEvent.h>

struct Actor;
struct PlayerCharacter;

// Our deaths of engine actors (future hooks/death).
namespace DeathCalls
{
void Kill(Actor& aActor) noexcept;
// A copy's kill as its owner's went: KillImpl performs the owner's death action (true if taken).
bool KillWithDeathAction(Actor& aActor, const ActionEvent& acAction) noexcept;
// A copy on its owner's stream dies with its owner: KillImpl's effects (37896: life state, death items, its
// drops), its own death action refused as any action of a copy's: the death's clip is its stream's.
void KillBesideGraph(Actor& aActor, const ActionEvent& acAction) noexcept;
// A copy dies by its own clip's kill, counted under its hold (ReplayState::ClipKills): KillImpl as the task would run
// it, by its copy's killer.
void KillByClip(Actor& aActor) noexcept;
// Back from a real death (docs/design/death.md, "Real death"): alive, every permanent effect cast again, its
// skeleton out of the death ragdoll and the camera its own.
void Revive(PlayerCharacter& aPlayer) noexcept;
// While held, a dying or dead player never reloads (fPlayerDeathReloadTime raised; 40748 counts it down).
void HoldDeathReload(bool aHold) noexcept;
} // namespace DeathCalls
