#pragma once
#include <Havok/BodyEvents.h>
#include <optional>

struct Actor;
struct TESForm;
struct hkbRagdollDriver;

namespace Hooks
{
struct PhysicsCallbacks
{
    void (*change)(const TESForm*, uint32_t);
    void (*motion)(const SetMotionTypeFunctor*);
    void (*interaction)(const void*, const InteractionEvent*, InteractionResult*);
    bool (*impulse)(const hkpRigidBody*, const float*);
    bool (*hold)(const Actor*);
    void (*driven)(const hkbRagdollDriver*);
    std::optional<bool> (*collision)(uint32_t, uint32_t);
};

void SetPhysicsCallbacks(PhysicsCallbacks aCallbacks);
std::optional<bool> BodyCollision(uint32_t aFirst, uint32_t aSecond);
} // namespace Hooks
