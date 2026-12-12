#include <AI/AIProcess.h>
#include <Animation/GraphReference.h>
#include <BSAnimationGraphManager.h>
#include <Forms/TESBoundObject.h>
#include <Functions/Havok.h>
#include <Functions/Misc.h>
#include <Havok/Ragdoll.h>
#include <Havok/bhkCharacterController.h>
#include <Misc/MiddleProcess.h>
#include <Misc/TaskQueueInterface.h>
#include <NetImmerse/NiNode.h>
#include <RTTI.h>
#include <Utils.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/World/WorldRefs.h>

namespace Coop::Native
{
namespace
{
GraphReference<BSAnimationGraphManager> Graphs(TESObjectREFR* apRef)
{
    BSAnimationGraphManager* manager{};
    if (apRef && !apRef->IsDeleted() && apRef->GetNiNode())
        EngineVirtual(apRef->animationGraphHolder).GetBSAnimationGraph(&manager);
    return GraphReference<BSAnimationGraphManager>(manager);
}

// 40063 gives a seated actor a target for a crosshair that now passes through its capsule.
bool SetBodies(Actor& aActor, BipedState aTarget)
{
    const auto* process = aActor.currentProcess;
    const auto* controller = process && process->middleProcess ? process->middleProcess->charController : nullptr;
    auto* root = aActor.GetNiNode();
    auto* queue = TaskQueueInterface::Get();
    if (!root || !controller || !queue || !aActor.parentCell)
        return false;

    const auto stepping = GraphsStepPhysics(aActor);
    if (!stepping)
        return false;
    const hkpRigidBody* first{};
    bool dynamic{};
    for (const auto* body : RagdollBodiesOf(aActor))
        if (body && body->referencedObject)
        {
            if (!first)
                first = body->referencedObject;
            dynamic |= body->referencedObject->IsDynamic();
        }
    if (!first)
        return false;
    uint32_t filter{};
    controller->GetCollisionFilterInfo(filter);
    const uint32_t group = filter >> 16;
    const FurnitureBodies seen{aActor.BodiesLayer(), *stepping, dynamic, first->world != nullptr,
                               (first->CollisionFilterInfo() >> 16) == group};
    ENGINE_FUNCTION(add, 36922);
    ENGINE_FUNCTION(motion, 36925);
    ENGINE_FUNCTION(layer, 36929);
    for (const auto step : seen.Steps(aTarget))
        switch (step)
        {
        case FurnitureStep::Detach:
            if (!SetGraphsStepPhysics(aActor, false))
                return false;
            break;
        case FurnitureStep::Remove:
            queue->QueueRemoveFromWorld(root);
            break;
        case FurnitureStep::Keyframe:
            motion(queue, root, hkpRigidBody::kKeyframed, false);
            break;
        case FurnitureStep::Layer:
            layer(queue, root, aTarget.layer, group);
            break;
        case FurnitureStep::Add:
            add(queue, root, nullptr, 0);
            break;
        case FurnitureStep::Attach:
            return SetGraphsStepPhysics(aActor, true);
        }
    return true;
}
} // namespace

bool ActorCopies::Seat(const PlaybackActor& aActor, bool aSeated, BipedState aBiped, ObjectAddress aFurniture)
{
    auto* entry = Find(aActor.Key());
    return entry && entry->Furniture(aSeated, aBiped, aFurniture);
}

bool ActorCopies::Entry::Furniture(bool aSeated, BipedState aBiped, ObjectAddress aFurniture)
{
    if (!aSeated && !sitting)
        return true;
    const auto ref = Resolve();
    auto* actor = ref.Get();
    if (!actor)
        return false;
    const RegisteredActor heldActor{key, handle, body.identity, model, graph};
    auto own = Graphs(actor);
    const bool current = own && heldActor.Matches(actor) && graph->manager == own.get();
    const bool busy = actor->IsDead() || actor->IsInKillMove() || actor->LiesInRagdoll() ||
                      actor->actorState.GetKnockState() || actor->GetRiddenMount();
    // Ragdolls and mounts own the bodies for the duration of their interaction.
    if (!current && !busy)
        return false;
    const bool done = busy || SetBodies(*actor, aBiped);
    sitting = aSeated || !done;

    if (aFurniture.form && !aFurniture.handle && aFurniture.form < 0xff000000)
        if (auto* object = Cast<TESObjectREFR>(TESForm::GetById(aFurniture.form)); object && !object->IsDeleted())
            aFurniture.handle = object->GetHandle().handle.iBits;
    const HeldObject held(aFurniture);
    auto* object = held.Get();
    const bool furniture = object && object->baseForm && object->baseForm->formType == FormType::Furniture;
    auto next = Graphs(aSeated && !busy && furniture ? object : nullptr);
    if (current && linkedGraph == key.graph && dependent.get() == next.get())
        return done;
    // Pin the old dependent across removal. A replacement manager starts without our old link.
    if (dependent && current && linkedGraph == key.graph)
    {
        ENGINE_FUNCTION(remove, 63366);
        auto* old = dependent.get();
        remove(own.get(), &old);
    }
    dependent.reset();
    linkedGraph = 0;
    if (own && next && own.get() != next.get())
    {
        ENGINE_FUNCTION(link, 63364);
        auto* manager = next.get();
        if (link(own.get(), &manager, true))
        {
            dependent = std::move(next);
            linkedGraph = key.graph;
        }
    }
    return done;
}
} // namespace Coop::Native
