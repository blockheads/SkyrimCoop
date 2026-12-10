#pragma once

#include <cstdint>
#include <entt/entt.hpp>

struct World;
struct RemoteAnimationComponent;

// What a copy takes from its owner's due actions each frame, beside its stream (Code/hooks/Copy/Animation.cpp does it).
namespace CopyAnimation
{
void Update(World& aWorld, entt::entity aEntity, uint32_t aFormId, RemoteAnimationComponent& aAnimationComponent, uint64_t aTick) noexcept;
} // namespace CopyAnimation
