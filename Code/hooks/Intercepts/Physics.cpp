#include <BSCore/LockOrder.h>
#include <Functions/Actor.h>
#include <Functions/Forms.h>
#include <Functions/Havok.h>
#include <Functions/Papyrus.h>
#include <Hooks/Initializer.h>
#include <Hooks/Memory.h>
#include <Hooks/Detour.h>
#include <Intercepts/Physics.h>
#include <RuntimeVersion.h>
#include <VersionDb.h>
#include <cstring>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
PhysicsCallbacks s_callbacks{};

struct RunMotion : Detour<56332>
{
    static void* Hook(SetMotionTypeFunctor* apFunctor, void* apResult)
    {
        if (s_callbacks.motion)
            s_callbacks.motion(apFunctor);
        return Real(apFunctor, apResult);
    }
};

struct Interaction : Detour<79133>
{
    static constexpr bool kRecorded = false;
    static void Hook(void* apListener, void* apProxy, const InteractionEvent* apEvent, InteractionResult* apResult)
    {
        Real(apListener, apProxy, apEvent, apResult);
        if (s_callbacks.interaction)
            s_callbacks.interaction(apListener, apEvent, apResult);
    }
};

struct UpdateKnock : Detour<39896>
{
    static constexpr bool kRecorded = false;
    static void Hook(AIProcess* apProcess, Actor* apActor)
    {
        if (!s_callbacks.hold || !s_callbacks.hold(apActor))
            Real(apProcess, apActor);
    }
};

template <uint32_t Id> struct Drive : Detour<Id>
{
    static constexpr bool kRecorded = false;
    static void Hook(hkbRagdollDriver* apDriver, float aDelta, const hkbContext* apContext,
                     hkbGeneratorOutput* apOutput)
    {
        Detour<Id>::Real(apDriver, aDelta, apContext, apOutput);
        if (s_callbacks.driven)
            s_callbacks.driven(apDriver);
    }
};

// The one point impulse inside 38628. Combat already scopes the swinging actor.
void SwingImpulse(hkpRigidBody::Motion* apMotion, const float* apImpulse, const float* apPoint)
{
    if (s_callbacks.impulse && s_callbacks.impulse(BodyOf(apMotion), apImpulse))
        return;
    using Apply = void(hkpRigidBody::Motion*, const float*, const float*);
    reinterpret_cast<Apply*>(apMotion->vtable[0x14])(apMotion, apImpulse, apPoint);
}

Initializer s_physics([] {
    if constexpr (!SkyrimRuntime::PhysicsSites)
        return;
    Install<RunMotion>();
    Install<Interaction>();
    Install<Drive<58291>>();
    Install<Drive<58292>>();
    LockOrder::IgnoreFrames(EntryOf<Drive<58291>>());
    LockOrder::IgnoreFrames(EntryOf<Drive<58292>>());
    Install<UpdateKnock>();

    const VersionDbPtr<uint8_t> swing(38628);
    auto* call = swing.Get() ? swing.Get() + SkyrimRuntime::SwingImpulseCall : nullptr;
    constexpr uint8_t expected[]{0xFF, 0x90, 0xA0, 0, 0, 0};
    if (!call || std::memcmp(call, expected, sizeof(expected)) != 0)
    {
        spdlog::error("Physics could not identify the swing impulse call");
        return;
    }
    PutCall(call, &SwingImpulse);
    Nop(call + 5, 1);
});
} // namespace

void SetPhysicsCallbacks(PhysicsCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}

std::optional<bool> BodyCollision(uint32_t aFirst, uint32_t aSecond)
{
    return s_callbacks.collision ? s_callbacks.collision(aFirst, aSecond) : std::nullopt;
}
} // namespace Hooks
