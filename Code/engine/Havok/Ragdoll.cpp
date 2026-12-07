#include <Havok/Ragdoll.h>

#include <BSAnimationGraphManager.h>
#include <Forms/TESObjectCELL.h>
#include <Havok/bhkWorldM.h>
#include <Havok/hkEventContext.h>
#include <Misc/TaskQueueInterface.h>
#include <TESObjectREFR.h>
#include <Utils.h>

#include <algorithm>

std::vector<bhkWorldObject*> HeldBodiesOf(TESObjectREFR& aActor) noexcept
{
    NiNode* p3D = aActor.IsDeleted() ? nullptr : aActor.GetNiNode();
    if (!p3D)
        return {};
    const auto cRagdoll = RagdollBodiesOf(aActor);
    std::vector<bhkWorldObject*> held;
    for (bhkNiCollisionObject* pCollision : CollisionObjectsOf(*p3D))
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

bool RagdollInWorld(const BShkbAnimationGraph& acGraph) noexcept
{
    using TRagdollInWorld = bool(const BShkbAnimationGraph*);
    POINTER_SKYRIMSE(TRagdollInWorld, s_ragdollInWorld, 63564);
    return s_ragdollInWorld(&acGraph);
}

void ListForPhysicsStep(BShkbAnimationGraph& aGraph) noexcept
{
    using TResetFrameFlags = void(hkbRagdollDriver*, hkEventContext*);
    using TAddGraph = char(void*, BShkbAnimationGraph*);
    using TAddStepListener = int64_t(bhkWorldM*, void*);
    POINTER_SKYRIMSE(TResetFrameFlags, s_resetFrameFlags, 58290);
    POINTER_SKYRIMSE(TAddGraph, s_addGraph, 63761);
    POINTER_SKYRIMSE(TAddStepListener, s_addStepListener, 77924);
    POINTER_SKYRIMSE(void, s_listener, 385965); // GraphPhysicsStepListener
    // 63587's own block (0x140BCF13D).
    if (!RagdollInWorld(aGraph) || aGraph.noRagdollPasses)
        return;
    hkEventContext context(&aGraph.character, aGraph.hkWorldM->GetWorld());
    s_resetFrameFlags(aGraph.character.ragdollDriver, &context);
    s_addGraph(s_listener.Get(), &aGraph);
    s_addStepListener(aGraph.hkWorldM, s_listener.Get());
}

std::optional<bool> GraphsStepPhysics(const TESObjectREFR& acActor) noexcept
{
    BSAnimationGraphManager* pManager = nullptr;
    if (!EngineVirtual(acActor.animationGraphHolder).GetBSAnimationGraph(&pManager) || !pManager)
        return std::nullopt;
    std::optional<bool> step;
    {
        BSScopedLock<BSRecursiveLock> _{pManager->lock};
        for (uint32_t i = 0; i < pManager->animationGraphs.size && !step.value_or(false); ++i)
            if (const BShkbAnimationGraph* pGraph = pManager->animationGraphs.Get(i))
                step = pGraph->hkWorldM != nullptr;
    }
    pManager->Release();
    return step;
}

bool SetGraphsStepPhysics(TESObjectREFR& aActor, bool aStep) noexcept
{
    void* pWorld = aStep && aActor.parentCell ? aActor.parentCell->GetbhkWorld() : nullptr;
    const auto cStep = GraphsStepPhysics(aActor);
    if (!cStep || *cStep == aStep || (aStep && !pWorld))
        return false;
    BSAnimationGraphManager* pManager = nullptr;
    if (!EngineVirtual(aActor.animationGraphHolder).GetBSAnimationGraph(&pManager) || !pManager)
        return false;
    if (aStep)
    {
        BSScopedLock<BSRecursiveLock> _{pManager->lock}; // the update lock 39912 holds (+0xA0)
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
    using TSetWorld = void(void*, WorldArgument*);
    POINTER_SKYRIMSE(TSetWorld, s_setWorld, 38087); // IAnimationGraphManagerHolder::SetWorld, under the manager's lock
    s_setWorld(&aActor.animationGraphHolder, &argument);
    return true;
}

std::vector<bhkWorldObject*> RagdollBodiesOf(const TESObjectREFR& acActor) noexcept
{
    std::vector<bhkWorldObject*> bodies;
    BSAnimationGraphManager* pManager = nullptr;
    if (!EngineVirtual(acActor.animationGraphHolder).GetBSAnimationGraph(&pManager) || !pManager)
        return bodies;
    {
        BSScopedLock<BSRecursiveLock> _{pManager->lock};
        BShkbAnimationGraph* pGraph = pManager->animationGraphIndex < pManager->animationGraphs.size
                                          ? pManager->animationGraphs.Get(pManager->animationGraphIndex)
                                          : nullptr;
        const hkbRagdollDriver* pDriver = pGraph ? pGraph->character.ragdollDriver : nullptr;
        const hkaRagdollInstance* pRagdoll = pDriver ? pDriver->ragdoll : nullptr;
        if (pRagdoll && pRagdoll->rigidBodies)
            for (int32_t i = 0; i < pRagdoll->rigidBodyCount && i < 255; ++i)
                bodies.push_back(pRagdoll->rigidBodies[i] ? pRagdoll->rigidBodies[i]->userData : nullptr);
    }
    pManager->Release();
    return bodies;
}

