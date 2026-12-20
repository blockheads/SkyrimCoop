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
#include <Utils.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/World/WorldRefs.h>
#include <spdlog/spdlog.h>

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

ObjectAddress Address(ObjectAddress aObject)
{
    if (aObject.form && !aObject.handle && aObject.form < 0xff000000)
    {
        auto* form = TESForm::GetById(aObject.form);
        if (form && form->formType == FormType::Reference && !form->IsDeleted())
            aObject.handle = static_cast<TESObjectREFR*>(form)->GetHandle().handle.iBits;
    }
    return aObject;
}

TESObjectREFR* FurnitureRef(const HeldObject& aHeld)
{
    auto* ref = aHeld.Get();
    return ref && !ref->IsDeleted() && ref->baseForm->formType == FormType::Furniture ? ref : nullptr;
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
    spdlog::debug("Copy {:08X} bones to layer {}: now layer {}, in world {}, own group {}, dynamic {}, {} steps",
                  aActor.formID, aTarget.layer, seen.layer, seen.inWorld, seen.ownGroup, seen.dynamic,
                  seen.Steps(aTarget).size());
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

std::optional<FurnitureReading> ActorCopies::ReadFurniture(const PlaybackActor& aActor, ObjectAddress aFurniture) const
{
    const auto& key = aActor.Key();
    const auto it = m_entries.find(key.body.actor);
    if (it == m_entries.end() || it->second.key != key || !key.model || !key.graph)
        return {};
    const auto& entry = it->second;
    const auto ref = entry.Resolve();
    auto* actor = ref.Get();
    if (!actor || actor->GetNiNode() != entry.model || !entry.graph || entry.graph->retired.load())
        return {};
    const auto* process = actor->currentProcess;
    const auto* controller = process && process->middleProcess ? process->middleProcess->charController : nullptr;
    const HeldObject held(Address(aFurniture));
    auto* object = FurnitureRef(held);
    return FurnitureReading{.model = reinterpret_cast<uintptr_t>(object ? object->GetNiNode() : nullptr),
                            .controller = reinterpret_cast<uintptr_t>(controller),
                            .dead = actor->IsDead(),
                            .knocked = actor->actorState.GetKnockState() != 0,
                            .mounted = actor->GetRiddenMount() != nullptr,
                            .paired = actor->IsInKillMove()};
}

bool ActorCopies::Seat(const PlaybackActor& aActor, FurnitureWork aWork, BipedState aBiped, ObjectAddress aFurniture)
{
    auto* entry = Find(aActor.Key());
    return entry && entry->Furniture(aWork, aBiped, aFurniture);
}

bool ActorCopies::Entry::Furniture(FurnitureWork aWork, BipedState aBiped, ObjectAddress aFurniture)
{
    if (aWork != FurnitureWork::Sit && !sitting)
        return true;
    const auto ref = Resolve();
    auto* actor = ref.Get();
    const RegisteredActor heldActor{key, handle, body.identity, model, graph};
    if (!actor || !heldActor.Matches(actor))
        return false;
    const auto own = Graphs(actor);
    if (!own || graph->manager != own.get())
        return false;

    // A direct retirement can enter here without a preceding observation.
    const bool busy =
        actor->IsDead() || actor->actorState.GetKnockState() || actor->IsInKillMove() || actor->GetRiddenMount();
    const bool seat = aWork == FurnitureWork::Sit && !busy;
    bool done = aWork == FurnitureWork::Unlink;
    if (aWork == FurnitureWork::Fall)
    {
        // Resume 63562 without resetting, keyframing or removing an active ragdoll.
        done = GraphsStepPhysics(*actor).value_or(false) || SetGraphsStepPhysics(*actor, true, RagdollReset::Keep);
    }
    else if (seat || (aWork == FurnitureWork::Stand && !busy))
        done = SetBodies(*actor, aBiped);
    spdlog::debug("Copy {:08X} seat work {} to layer {}: busy {}, was sitting {}, done {}", actor->formID,
                  static_cast<int>(aWork), aBiped.layer, busy, sitting, done);
    sitting = aWork != FurnitureWork::Stand || !done;

    const HeldObject held(seat ? Address(aFurniture) : ObjectAddress{});
    auto next = Graphs(FurnitureRef(held));
    if (linkedGraph == key.graph && dependent.get() == next.get())
        return done;
    // Pin the old dependent across removal. A replacement manager starts without our old link.
    if (dependent && linkedGraph == key.graph)
    {
        ENGINE_FUNCTION(remove, 63366);
        auto* old = dependent.get();
        remove(own.get(), &old);
    }
    dependent.reset();
    linkedGraph = 0;
    if (next && own.get() != next.get())
    {
        ENGINE_FUNCTION(link, 63364);
        auto* manager = next.get();
        if (!link(own.get(), &manager, true))
            return false;
        dependent = std::move(next);
        linkedGraph = key.graph;
    }
    return done;
}
} // namespace Coop::Native
