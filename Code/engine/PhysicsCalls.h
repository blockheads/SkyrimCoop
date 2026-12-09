#pragma once

#include <Structs/BodyFrame.h>

#include <cstdint>

struct Actor;

// Our calls on a copy's body (future hooks/physics), defined in Havok/CopyRagdollPhysics.cpp.
// A copy holding its pose takes no graph update, so nothing drives its ragdoll: its limbs would fall.
void HoldCopyRagdollStill(const Actor& aCopy) noexcept;
// Queues the owner's body frame for the copy, placed at once or blended.
void QueueCopyBodyFrame(uint32_t aFormId, const BodyFrame& acFrame, bool aPlace, bool aRest = false) noexcept;
