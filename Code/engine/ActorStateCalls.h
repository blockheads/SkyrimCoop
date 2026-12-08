#pragma once

struct Actor;
struct BGSScene;

// Our calls on an actor's AI state (future hooks/actorstate). Each lives beside the hook it passes.
namespace ActorStateCalls
{
// The scene it plays a part in, as this game runs it: GetCurrentScene (37247) past our hook (Copy/AiState.cpp), not a
// copy's owner's.
[[nodiscard]] BGSScene* GetOwnCurrentScene(const Actor& acActor) noexcept;
} // namespace ActorStateCalls
