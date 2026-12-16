#pragma once
#include <optional>
#include <Havok/bhkCollision.h>

// 79133 reads the interaction through the proxy listener, 0x10 before the controller.
struct InteractionEvent
{
    float position[4];
    float normal[4];
    float objectImpulse;
    float timestep;
    float projectedVelocity;
    float objectMassInv;
    hkpRigidBody* body;
};

struct InteractionResult
{
    float objectImpulse[4];
    float impulsePosition[4];
};
static_assert(offsetof(InteractionEvent, body) == 0x30);
static_assert(offsetof(InteractionResult, impulsePosition) == 0x10);

inline const void* InteractionController(const void* apListener)
{
    return static_cast<const uint8_t*>(apListener) + 0x10;
}

inline const hkpRigidBody* BodyOf(const hkpRigidBody::Motion* apMotion)
{
    return reinterpret_cast<const hkpRigidBody*>(reinterpret_cast<const uint8_t*>(apMotion) -
                                                 offsetof(hkpRigidBody, motion));
}

// SkyrimScript::SetMotionTypeFunctor, constructed in 56232 and executed by 56332.
struct SetMotionTypeFunctor
{
    void* vtable;
    uint32_t refCount;
    uint32_t stackId;
    uint32_t reference;
    uint32_t motionType;
    void* vm;
    bool allowActivate;
};
static_assert(offsetof(SetMotionTypeFunctor, reference) == 0x10);
static_assert(offsetof(SetMotionTypeFunctor, motionType) == 0x14);
static_assert(offsetof(SetMotionTypeFunctor, allowActivate) == 0x20);
