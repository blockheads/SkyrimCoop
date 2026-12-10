#pragma once

#include <cstdint>
#include <entt/entt.hpp>

struct World;
struct RemoteAnimationComponent;
class CopyActor;

// What a copy takes from its owner's due actions each frame, beside its stream (Code/hooks/Copy/Animation.cpp does it).
namespace CopyAnimation
{
void Update(World& aWorld, entt::entity aEntity, uint32_t aFormId, RemoteAnimationComponent& aAnimationComponent, uint64_t aTick) noexcept;
// A copy may start a pair with this game's own actor (StartPair 32803): off its stream, which is held from aPairTick
// until its next point, and its graph ready. Every pair played here asks this.
[[nodiscard]] bool ReadyForPair(World& aWorld, const CopyActor& acCopy, uint64_t aPairTick) noexcept;
} // namespace CopyAnimation
