#pragma once

#include <Values/ActorValues.h>
#include <actorstate/FactionsPart.h>

struct Actor;
struct TESObjectREFR;
struct BGSScene;

// Our calls on an actor's AI state (future hooks/actorstate). Each lives beside the hook it passes.
namespace ActorStateCalls
{
// The scene it plays a part in, as this game runs it: GetCurrentScene (37247) past our hook (Copy/AiState.cpp), not a
// copy's owner's.
[[nodiscard]] BGSScene* GetOwnCurrentScene(const Actor& acActor) noexcept;
FactionsPart GetFactions(const Actor& acActor) noexcept;
void SetFactions(Actor& aActor, const FactionsPart& acFactions) noexcept;
void SetActorValues(Actor& aActor, const ActorValues& acActorValues) noexcept;
// A copy: that furniture's graphs get its graphs' events, as 39912 links an owner's (AddDependent 63364, the last
// one unlinked by RemoveDependent 63366); null unlinks (docs/re/systems/furniture-graphs.md).
void LinkFurnitureGraphs(Actor& aActor, TESObjectREFR* apFurniture) noexcept;
// No longer a copy: its own do-nothing package ends, and it picks one of its own.
void EndReleasedCopyPackage(Actor& aActor) noexcept;
void InitiateDoNothingPackage(Actor& aActor) noexcept;
} // namespace ActorStateCalls
