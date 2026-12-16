#include <Havok/Ragdoll.h>

#include <BSAnimationGraphManager.h>
#include <Forms/TESObjectCELL.h>
#include <Havok/bhkWorldM.h>
#include <Havok/hkEventContext.h>
#include <Misc/TaskQueueInterface.h>
#include <TESObjectREFR.h>
#include <Utils.h>

#include <algorithm>
#include <Functions/Havok.h>

std::vector<bhkWorldObject*> HeldBodiesOf(TESObjectREFR& aActor) noexcept
{
    NiNode* p3D = aActor.IsDeleted() ? nullptr : aActor.GetNiNode();
    if (!p3D)
        return {};
    const auto cRagdoll = RagdollBodiesOf(aActor);
    std::vector<bhkWorldObject*> held;
    for (const bhkNiCollisionObject* pCollision : CollisionObjectsOf(*p3D))
        if (bhkWorldObject* pBody = pCollision ? pCollision->body : nullptr;
            pBody && pBody->referencedObject && std::ranges::find(cRagdoll, pBody) == cRagdoll.end())
            held.push_back(pBody);
    return held;
}

bool QueueRagdollOutOfWorld(TESObjectREFR& aActor) noexcept
{
    NiAVObject* p3D = aActor.Get3D1(false);
    TaskQueueInterface* pQueue = TaskQueueInterface::Get();
    if (!p3D || !pQueue)
        return false;
    pQueue->QueueRemoveFromWorld(p3D);
    return true;
}

void ListForPhysicsStep(BShkbAnimationGraph& aGraph) noexcept
{
    ENGINE_FUNCTION(inWorld, 63564);
    if (!aGraph.hkWorldM || !inWorld(&aGraph))
        return;
    ENGINE_FUNCTION(clearFlags, 58290);
    ENGINE_FUNCTION(addGraph, 63761);
    ENGINE_FUNCTION(addListener, 77924);
    POINTER_SKYRIMSE(void, listener, 385965); // GraphPhysicsStepListener
    hkEventContext context(&aGraph.character, aGraph.hkWorldM->GetWorld());
    clearFlags(aGraph.character.ragdollDriver, &context);
    addGraph(listener.Get(), &aGraph);
    addListener(aGraph.hkWorldM, listener.Get());
}

std::optional<bool> GraphsStepPhysics(const TESObjectREFR& acActor) noexcept
{
    BSAnimationGraphManager* pManager = nullptr;
    if (!EngineVirtual(acActor.animationGraphHolder).GetBSAnimationGraph(&pManager) || !pManager)
        return std::nullopt;
    std::optional<bool> step;
    {
        const BSScopedLock<BSRecursiveLock> _{pManager->lock};
        for (uint32_t i = 0; i < pManager->animationGraphs.size && !step.value_or(false); ++i)
            if (const BShkbAnimationGraph* pGraph = pManager->animationGraphs.Get(i))
                step = pGraph->hkWorldM != nullptr;
    }
    pManager->Release();
    return step;
}

bool SetGraphsStepPhysics(TESObjectREFR& aActor, bool aStep, RagdollReset aReset) noexcept
{
    void* pWorld = aStep && aActor.parentCell ? aActor.parentCell->GetbhkWorld() : nullptr;
    const auto cStep = GraphsStepPhysics(aActor);
    if (!cStep || *cStep == aStep || (aStep && !pWorld))
        return false;
    BSAnimationGraphManager* pManager = nullptr;
    if (!EngineVirtual(aActor.animationGraphHolder).GetBSAnimationGraph(&pManager) || !pManager)
        return false;
    if (aStep && aReset == RagdollReset::Reset)
    {
        const BSScopedLock<BSRecursiveLock> _{pManager->lock}; // the update lock 39912 holds (+0xA0)
        for (uint32_t i = 0; i < pManager->animationGraphs.size; ++i)
            if (BShkbAnimationGraph* pGraph = pManager->animationGraphs.Get(i))
                EngineVirtual(*pGraph).ResetRagdoll();
    }
    pManager->Release();
    // The visitor's argument: the world and a flag it sets once a graph took it.
    struct WorldArgument
    {
        void* pWorld;
        bool Done;
    } argument{pWorld, false};
    ENGINE_FUNCTION(s_setWorld, 38087); // IAnimationGraphManagerHolder::SetWorld, under the manager's lock
    s_setWorld(&aActor.animationGraphHolder, &argument);
    return true;
}

namespace
{
template <class Read> void ReadRagdoll(const TESObjectREFR& acActor, Read aRead) noexcept
{
    BSAnimationGraphManager* pManager = nullptr;
    if (!EngineVirtual(acActor.animationGraphHolder).GetBSAnimationGraph(&pManager) || !pManager)
        return;
    {
        const BSScopedLock<BSRecursiveLock> _{pManager->lock};
        const BShkbAnimationGraph* pGraph = pManager->animationGraphIndex < pManager->animationGraphs.size
                                          ? pManager->animationGraphs.Get(pManager->animationGraphIndex)
                                          : nullptr;
        const hkbRagdollDriver* pDriver = pGraph ? pGraph->character.ragdollDriver : nullptr;
        const hkaRagdollInstance* pRagdoll = pDriver ? pDriver->ragdoll : nullptr;
        if (pRagdoll && pRagdoll->rigidBodies && pRagdoll->rigidBodyCount > 0)
            aRead(*pRagdoll);
    }
    pManager->Release();
}
} // namespace

hkpRigidBody* FirstRagdollBody(const TESObjectREFR& acActor) noexcept
{
    hkpRigidBody* first = nullptr;
    ReadRagdoll(acActor, [&](const auto& aRagdoll) { first = aRagdoll.rigidBodies[0]; });
    return first;
}

std::vector<bhkWorldObject*> RagdollBodiesOf(const TESObjectREFR& acActor) noexcept
{
    std::vector<bhkWorldObject*> bodies;
    ReadRagdoll(acActor, [&](const auto& aRagdoll) {
        for (int32_t i = 0; i < aRagdoll.rigidBodyCount && i < 255; ++i)
            bodies.push_back(aRagdoll.rigidBodies[i] ? aRagdoll.rigidBodies[i]->userData : nullptr);
    });
    return bodies;
}

