#pragma once

#include <cstdint>
#include <entt/entt.hpp>

struct ActionEvent;
struct World;
struct RemoteAnimationComponent;
class CopyActor;
class OwnedActor;

// What a copy takes from its owner's due actions each frame, beside its stream (Code/hooks/Copy/Animation.cpp does it).
namespace CopyAnimation
{
enum class PairStart : uint8_t
{
    kWaiting, // held off stream, graph not ready, or yielded clip still leaving
    kDone,    // started (or tried once), nothing holding this frame back
};

void Update(World& aWorld, entt::entity aEntity, uint32_t aFormId, RemoteAnimationComponent& aAnimationComponent, uint64_t aTick) noexcept;
// Start a real pair (StartPair 32803) between a copy and this game's own actor: off stream, graph ready, optional yield.
[[nodiscard]] PairStart StartLocalPair(World& aWorld, const CopyActor& acCopy, const OwnedActor& acOwn,
                                       RemoteAnimationComponent& aAnim, const ActionEvent& acAction, bool aYieldIfBusy) noexcept;
} // namespace CopyAnimation
