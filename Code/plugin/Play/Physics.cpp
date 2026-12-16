#include <Intercepts/Physics.h>
#include <Play/Physics.h>
#include <adapters/Combat/Fighting.h>

namespace Coop::Runtime
{
void ConnectPhysics(const Native::Simulation& aSimulation)
{
    static const auto& bodies = aSimulation;
    Hooks::SetPhysicsCallbacks({
        .motion = [](const SetMotionTypeFunctor* aFunctor) { bodies.Motion(aFunctor); },
        .interaction = [](const void* aListener, const InteractionEvent* aEvent,
                          InteractionResult* aResult) { bodies.Interaction(aListener, aEvent, aResult); },
        .impulse = [](const hkpRigidBody* aBody,
                      const float* aImpulse) { return bodies.Impulse(Native::Fighting::Swinger(), aBody, aImpulse); },
        .hold = [](const Actor* aActor) { return bodies.Hold(aActor); },
        .driven = [](const hkbRagdollDriver* aDriver) { bodies.Driven(aDriver); },
        .collision = [](uint32_t aFirst, uint32_t aSecond) { return bodies.Collision(aFirst, aSecond); },
    });
}
} // namespace Coop::Runtime
