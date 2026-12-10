#pragma once

#include <animation/LocalAnimationComponent.h>
#include <animation/RemoteAnimationComponent.h>
#include <core/FormIdComponent.h>
#include <core/LocalComponent.h>

struct World;
struct ReferencesMoveRequest;

// An actor's action queue (a copy's is filled from its owner's) and an action's target between games. What a copy
// takes from the queue is Code/sync/copy/Animation.
struct AnimationSystem
{
    // A new copy's empty queue.
    static void Setup(World& aWorld, entt::entity aEntity) noexcept;
    // An action's target between games: an actor by its session id (ActionEvent::TargetActor), any other reference
    // by its form id (the same in both games; a temporary one names nothing there and is dropped). Game thread.
    static void TargetToNetwork(ActionEvent& aAction) noexcept;
    static void TargetFromNetwork(ActionEvent& aAction) noexcept;
};
