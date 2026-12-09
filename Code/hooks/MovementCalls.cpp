#include <MovementCalls.h>
#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>
#include <Misc/TaskQueueInterface.h>
#include <Havok/bhkCharacterController.h>
#include <Havok/Ragdoll.h>
#include <movement/BodiesLayer.h>
#include <Functions/Misc.h>

bool MovementCalls::SetBodiesLayer(Actor& aActor, uint8_t aLayer, const Actor* apGroupOf) noexcept
{
    NiNode* pRoot = aActor.GetNiNode();
    const auto* pProcess = aActor.currentProcess;
    const auto* pController = pProcess && pProcess->middleProcess ? pProcess->middleProcess->charController : nullptr;
    // 58291 sets each body by its bone's keyframe track; a dynamic one poses its bone (78910), in the world or not.
    const hkpRigidBody* pBody = nullptr;
    bool anyDynamic = false;
    for (const bhkWorldObject* pEach : RagdollBodiesOf(aActor))
        if (pEach && pEach->referencedObject)
        {
            pBody = pBody ? pBody : pEach->referencedObject;
            anyDynamic |= pEach->referencedObject->IsDynamic();
        }
    if (!pRoot || !pController || !aActor.parentCell || !pBody)
        return false;
    // pBody is its first body, so aActor.BodiesLayer() is its layer.
    // Its own capsule's group, or its mount's: one group never collides, as SeatRider (40358) sets a rider's.
    const auto* pGroupProcess = apGroupOf ? apGroupOf->currentProcess : nullptr;
    const auto* pGroupController = pGroupProcess && pGroupProcess->middleProcess ? pGroupProcess->middleProcess->charController : nullptr;
    uint32_t groupFilter = 0;
    (pGroupController ? pGroupController : pController)->GetCollisionFilterInfo(groupFilter);
    const uint32_t cGroup = groupFilter >> 16;
    const auto cSteps = BodiesLayer::For(aActor.BodiesLayer(), aLayer, pBody->CollisionFilterInfo() >> 16 == cGroup, anyDynamic,
                                         pBody->world != nullptr);
    if (cSteps[0] == BodiesLayer::Op::kNone)
        return false;
    ENGINE_FUNCTION(s_addToWorld, 36922);
    ENGINE_FUNCTION(s_setMotionType, 36925);
    ENGINE_FUNCTION(s_setLayerAndGroup, 36929);
    TaskQueueInterface* pQueue = TaskQueueInterface::Get();
    if (!pQueue)
        return false;
    // The layer with its capsule's group (a rider's: its mount's); 39912 changes only the layer of bodies in the world.
    for (const BodiesLayer::Op cOp : cSteps)
        switch (cOp)
        {
        case BodiesLayer::Op::kRemove: pQueue->QueueRemoveFromWorld(pRoot); break;
        case BodiesLayer::Op::kKeyframe: s_setMotionType.Get()(pQueue, pRoot, hkpRigidBody::kKeyframed, false); break;
        case BodiesLayer::Op::kSetLayer: s_setLayerAndGroup.Get()(pQueue, pRoot, aLayer, cGroup); break;
        case BodiesLayer::Op::kAddToWorld: s_addToWorld.Get()(pQueue, pRoot, nullptr, 0); break;
        case BodiesLayer::Op::kNone: break;
        }
    return true;
}
