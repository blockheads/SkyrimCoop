#include <Havok/bhkCollision.h>

#include <BSCore/BSSpinLock.h>
#include <NetImmerse/NiAVObject.h>
#include <NetImmerse/NiNode.h>
#include <TESObjectREFR.h>

#include <iterator>
#include <utility>
#include <Functions/Core.h>
#include <Functions/Havok.h>

// Havok's xyzw, its units: a float[4] each (hkVector4, hkQuaternion), 16-byte aligned.
struct alignas(16) HavokVector
{
    float Values[4]{};
};

bhkWorld* WorldOf(const hkpRigidBody& acBody) noexcept
{
    return acBody.world ? acBody.world->userData : nullptr;
}

namespace
{
constexpr uint8_t kMaxBodies = 255;

// 60850 on aBody's island (world write lock held) if every other body is still and none kept awake; each body keeps
// its fastest speeds, not 60850's HK_REAL_MAX (physics.md, "When an island sleeps").
bool DeactivateIsland(hkpRigidBody& aBody, TStillToSleep apStill, const std::function<bool(const bhkWorldObject*)>& acKeepsAwake,
                      const std::function<bool(const bhkWorldObject*)>& acOwnMotion = {}) noexcept
{
    ENGINE_FUNCTION(s_deactivate, 60850);
    const hkpSimulationIsland* pIsland = aBody.simulationIsland;
    if (!pIsland || !pIsland->IsActive())
        return true;
    const auto cVector = [](const float(&acValues)[4]) { return glm::vec3(acValues[0], acValues[1], acValues[2]); };
    std::vector<std::pair<hkpRigidBody*, std::array<float, 2>>> fastest;
    for (int32_t i = 0; i < pIsland->entityCount; ++i)
    {
        hkpRigidBody* pOther = pIsland->entities[i];
        if (!pOther)
            continue;
        if (pOther != &aBody &&
            ((acKeepsAwake && acKeepsAwake(pOther->userData)) ||
             (!(acOwnMotion && acOwnMotion(pOther->userData)) &&
              !apStill(pOther->IsDynamic(), glm::length(cVector(pOther->linearVelocity)) * cHavokToGame,
                     glm::length(cVector(pOther->angularVelocity))))))
            return false;
        // An own body keeps 60850's HK_REAL_MAX: Havok's last test (62264) then lets its settling motion sleep too.
        if (!(acOwnMotion && acOwnMotion(pOther->userData)))
            fastest.push_back({pOther, {pOther->deactivationReference[0][3], pOther->deactivationReference[1][3]}});
    }
    s_deactivate(&aBody);
    for (auto& [pOther, cFastest] : fastest)
    {
        pOther->deactivationReference[0][3] = cFastest[0];
        pOther->deactivationReference[1][3] = cFastest[1];
    }
    return true;
}

HavokVector ToHavok(const glm::vec3& acPosition) noexcept
{
    const glm::vec3 cHavok = acPosition / cHavokToGame;
    return {{cHavok.x, cHavok.y, cHavok.z, 0.f}};
}

HavokVector ToHavok(const glm::quat& acRotation) noexcept
{
    return {{acRotation.x, acRotation.y, acRotation.z, acRotation.w}};
}

// bhkRigidBody::SetLinearVelocity (78089) and SetAngularVelocity (78090), from the game's units (radians/s either way).
void SetVelocities(bhkWorldObject& aBody, const glm::vec3& acLinear, const glm::vec3& acAngular) noexcept
{
    ENGINE_FUNCTION(s_setLinearVelocity, 78089);
    ENGINE_FUNCTION(s_setAngularVelocity, 78090);
    const HavokVector cLinear = ToHavok(acLinear);
    const HavokVector cAngular{{acAngular.x, acAngular.y, acAngular.z, 0.f}};
    s_setLinearVelocity(&aBody, &cLinear);
    s_setAngularVelocity(&aBody, &cAngular);
}

// bhkRigidBody::SetMotionType (78077, 1.6.1170: the body and the type; it takes the world's write lock and activates).
bool Keyframe(bhkWorldObject& aBody) noexcept
{
    if (aBody.referencedObject->motionType == hkpRigidBody::kKeyframed)
        return true;
    ENGINE_FUNCTION(s_setMotionType, 78077);
    s_setMotionType(&aBody, hkpRigidBody::kKeyframed);
    return aBody.referencedObject->motionType == hkpRigidBody::kKeyframed;
}

// hkpRigidBody::setMotionType (60908) as bhkRigidBody::SetMotionType (78077) calls it (the world's write lock, then
// the engine's motion type lock 411545), but not woken: a woken island runs the engine's activation listener (25857),
// which takes its reference's extra data lock under the world's (docs/re/systems/physics.md, "Motion type and
// kSetLocal"). Then kSetLocal as bhkCollisionObject::SetMotionType (78182) sets it.
bool SetMotionTypeAsleep(bhkNiCollisionObject& aCollision, hkpRigidBody& aBody, hkpRigidBody::MotionType aMotion) noexcept
{
    constexpr int cDoNotActivate = 0;
    constexpr int cFilterUpdateFullCheck = 0;
    ENGINE_FUNCTION(s_setMotionType, 60908);
    const VersionDbPtr<BSSpinLock> motionTypeLock(411545);
    TESObjectREFR* pReference = ReferenceOf(aBody);
    const BSWriteLockGuard worldLock(WorldOf(aBody)->worldLock);
    // The callback needs extra data. A cell unload may hold it while waiting for this world: defer, never wait here.
    BSReadWriteLock* pExtra = pReference ? &pReference->extraData.lock : nullptr;
    if (pExtra && !pExtra->TryLockForWrite())
        return false;
    struct UnlockExtra
    {
        explicit UnlockExtra(BSReadWriteLock* apLock) noexcept : pLock(apLock) {}
        ~UnlockExtra() { if (pLock) pLock->UnlockForWrite(); }
        NO_COPY_MOVE(UnlockExtra);
        BSReadWriteLock* pLock;
    };
    const UnlockExtra extraLock{pExtra};
    {
        BSSpinLock& lock = *motionTypeLock.Get();
        lock.Lock(1);
        s_setMotionType(&aBody, aMotion, cDoNotActivate, cFilterUpdateFullCheck, -2);
        lock.Unlock();
    }
    if (aBody.IsDynamic())
        aCollision.flags |= bhkNiCollisionObject::kSetLocal;
    else
        aCollision.flags &= ~bhkNiCollisionObject::kSetLocal;
    return true;
}
} // namespace

void HoldBodies(NiAVObject& aRoot) noexcept
{
    for (bhkWorldObject* pBody : RigidBodiesOf(aRoot))
        SetVelocities(*pBody, {}, {});
    aRoot.SetMotionType(hkpRigidBody::kKeyframed, true, false, false);
}

std::vector<bhkNiCollisionObject*> CollisionObjectsOf(NiAVObject& aRoot) noexcept
{
    std::vector<bhkNiCollisionObject*> collisions;
    std::vector<NiAVObject*> queue{&aRoot};
    for (size_t i = 0; i < queue.size() && collisions.size() < kMaxBodies; ++i)
    {
        NiAVObject* pObject = queue[i];
        if (bhkNiCollisionObject* pCollision = pObject->collisionObject; pCollision && pCollision->body && Cast<bhkRigidBody>(pCollision->body))
            collisions.push_back(pCollision);
        if (const auto* pNode = Cast<NiNode>(pObject))
            for (uint16_t child = 0; child < pNode->children.length; ++child)
                if (NiAVObject* pChild = pNode->children.data[child])
                    queue.push_back(pChild);
    }
    return collisions;
}

std::vector<bhkWorldObject*> RigidBodiesOf(NiAVObject& aRoot) noexcept
{
    std::vector<bhkWorldObject*> bodies;
    for (const bhkNiCollisionObject* pCollision : CollisionObjectsOf(aRoot))
        bodies.push_back(pCollision->body);
    return bodies;
}

void FollowBody(bhkNiCollisionObject& aCollision) noexcept
{
    constexpr size_t cUpdateNodeFromCollision = 0x2B;
    using TUpdate = void(bhkNiCollisionObject*);
    auto* const* pVtable = *reinterpret_cast<TUpdate***>(&aCollision);
    // Without kSetLocal 78382 writes the world transform only, which the node's update below puts back.
    const uint16_t cFlags = aCollision.flags;
    aCollision.flags |= bhkNiCollisionObject::kSetLocal;
    pVtable[cUpdateNodeFromCollision](&aCollision);
    aCollision.flags = cFlags;
    // Its children and bounds follow (NiAVObject::Update, 70251); its keyframed body is put where it already is.
    if (NiAVObject* pNode = aCollision.sceneObject)
        pNode->Update();
}

bool PlaceBody(bhkWorldObject& aBody, const glm::vec3& acPosition, const glm::quat& acRotation, const glm::vec3& acLinearVelocity,
               const glm::vec3& acAngularVelocity, bool aSimulated) noexcept
{
    const hkpRigidBody* pBody = aBody.referencedObject;
    if (!pBody || !WorldOf(*pBody) || (!aSimulated && !Keyframe(aBody)))
        return false;
    ENGINE_FUNCTION(s_setPositionAndRotation, 78082);
    const HavokVector cPosition = ToHavok(acPosition);
    const HavokVector cRotation = ToHavok(acRotation);
    s_setPositionAndRotation(&aBody, &cPosition, &cRotation);
    SetVelocities(aBody, acLinearVelocity, acAngularVelocity);
    return true;
}

bool TranslateRagdoll(const std::vector<bhkWorldObject*>& aBodies, const glm::vec3& aShift) noexcept
{
    const auto* first = aBodies.empty() || !aBodies.front() ? nullptr : aBodies.front()->referencedObject;
    auto* world = first ? WorldOf(*first) : nullptr;
    if (!world)
        return false;

    // Read the whole pose before changing any bone. 78082 takes its own world write lock.
    struct Pose
    {
        HavokVector position;
        HavokVector rotation;
    };
    std::vector<Pose> poses(aBodies.size());
    const auto offset = ToHavok(aShift);
    {
        const BSReadLockGuard guard(world->worldLock);
        for (size_t i = 0; i < aBodies.size(); ++i)
        {
            const auto* body = aBodies[i] ? aBodies[i]->referencedObject : nullptr;
            if (!body || WorldOf(*body) != world || !body->IsDynamic())
                return false;
            auto& pose = poses[i];
            for (size_t axis = 0; axis < 3; ++axis)
                pose.position.Values[axis] = body->translation[axis] + offset.Values[axis];
            std::memcpy(pose.rotation.Values, body->rotations[1], sizeof(pose.rotation.Values));
        }
    }
    ENGINE_FUNCTION(place, 78082);
    for (size_t i = 0; i < aBodies.size(); ++i)
        place(aBodies[i], &poses[i].position, &poses[i].rotation);
    return true;
}

bool SteerBody(bhkWorldObject& aBody, const glm::vec3& acLinearVelocity, const glm::vec3& acAngularVelocity) noexcept
{
    if (!aBody.referencedObject || !WorldOf(*aBody.referencedObject))
        return false;
    SetVelocities(aBody, acLinearVelocity, acAngularVelocity);
    return true;
}

bool SteerKeyframed(bhkWorldObject& aBody, const glm::vec3& acLinearVelocity, const glm::vec3& acAngularVelocity) noexcept
{
    if (!aBody.referencedObject || !WorldOf(*aBody.referencedObject) || !Keyframe(aBody))
        return false;
    SetVelocities(aBody, acLinearVelocity, acAngularVelocity);
    return true;
}

bool SleepBody(const bhkWorldObject& aBody, TStillToSleep apStill, const std::function<bool(const bhkWorldObject*)>& acKeepsAwake,
               const std::function<bool(const bhkWorldObject*)>& acOwnMotion) noexcept
{
    hkpRigidBody* pBody = aBody.referencedObject;
    bhkWorld* pWorld = pBody ? WorldOf(*pBody) : nullptr;
    if (!pWorld || !pBody->IsDynamic())
        return false;
    const BSWriteLockGuard _(pWorld->worldLock);
    return DeactivateIsland(*pBody, apStill, acKeepsAwake, acOwnMotion);
}

float BodyMass(const bhkWorldObject& acBody) noexcept
{
    // Returns a float in xmm0 (read in IDA: its callers take the low lane).
    ENGINE_FUNCTION(s_motionMass, 60959);
    return acBody.referencedObject ? s_motionMass(&acBody.referencedObject->motion) : 0.f;
}

std::vector<CollisionPartner> CollisionPartnersOf(const bhkWorldObject& acBody) noexcept
{
    const hkpRigidBody* pBody = acBody.referencedObject;
    bhkWorld* pWorld = pBody ? WorldOf(*pBody) : nullptr;
    if (!pWorld)
        return {};
    const BSReadLockGuard _(pWorld->worldLock);
    std::vector<CollisionPartner> partners;
    for (int32_t i = 0; i < pBody->collidable.entryCount; ++i)
        if (const hkpLinkedCollidable* pPartner = pBody->collidable.entries[i].partner)
            partners.push_back({pPartner->collisionFilterInfo, pPartner->Owner()});
    return partners;
}

std::vector<const hkpRigidBody*> TouchingOf(const bhkWorldObject& acBody) noexcept
{
    const hkpRigidBody* pBody = acBody.referencedObject;
    bhkWorld* pWorld = pBody ? WorldOf(*pBody) : nullptr;
    if (!pWorld)
        return {};
    const BSReadLockGuard _(pWorld->worldLock);
    std::vector<const hkpRigidBody*> touching;
    for (int32_t i = 0; i < pBody->collidable.entryCount; ++i)
        if (const hkpLinkedCollidable* pPartner = pBody->collidable.entries[i].partner)
            if (const hkpRigidBody* pOther = pPartner->Owner(); pOther && pOther != pBody && pOther->IsDynamic())
                touching.push_back(pOther);
    return touching;
}

std::optional<uint16_t> SetBodyGroup(bhkWorldObject& aBody, uint16_t aGroup) noexcept
{
    hkpRigidBody* pBody = aBody.referencedObject;
    bhkWorld* pWorld = pBody ? WorldOf(*pBody) : nullptr;
    if (!pWorld)
        return std::nullopt;
    const uint32_t cFilter = pBody->CollisionFilterInfo();
    const auto cWas = static_cast<uint16_t>(cFilter >> 16);
    if (cWas == aGroup)
        return cWas;
    const uint32_t cNew = (cFilter & 0xFFFF) | (static_cast<uint32_t>(aGroup) << 16);
    {
        const BSWriteLockGuard _(pWorld->worldLock);
        pBody->collidable.collisionFilterInfo = cNew;
    }
    ENGINE_FUNCTION(s_updateCollisionFilter, 77794);
    s_updateCollisionFilter(&aBody);
    return cWas;
}

bool SetBodyLayer(bhkWorldObject& aBody, uint8_t aLayer) noexcept
{
    hkpRigidBody* pBody = aBody.referencedObject;
    bhkWorld* pWorld = pBody ? WorldOf(*pBody) : nullptr;
    if (!pWorld)
        return false;
    {
        const BSWriteLockGuard _(pWorld->worldLock);
        pBody->collidable.collisionFilterInfo = (pBody->CollisionFilterInfo() & ~0x7Fu) | (aLayer & 0x7Fu);
    }
    ENGINE_FUNCTION(s_updateCollisionFilter, 77794);
    s_updateCollisionFilter(&aBody);
    return true;
}

bool FreeBody(bhkNiCollisionObject& aCollision, hkpRigidBody::MotionType aMotion, const glm::vec3& acLinearVelocity,
              const glm::vec3& acAngularVelocity, bool aAsleep, TStillToSleep apStill) noexcept
{
    bhkWorldObject* pWorldObject = aCollision.body;
    hkpRigidBody* pBody = pWorldObject ? pWorldObject->referencedObject : nullptr;
    if (!pBody || !WorldOf(*pBody))
        return false;
    if (aAsleep)
    {
        // Still from its hold; a rest at a teetering pose woken would roll off again.
        if (!SetMotionTypeAsleep(aCollision, *pBody, aMotion))
            return false;
        if (!pBody->IsDynamic())
            return false;
        const BSWriteLockGuard _(WorldOf(*pBody)->worldLock);
        // Still where it was put, for Havok's sleep test; written on the motion, as 78089 would wake it (lock order).
        std::fill(std::begin(pBody->linearVelocity), std::end(pBody->linearVelocity), 0.f);
        std::fill(std::begin(pBody->angularVelocity), std::end(pBody->angularVelocity), 0.f);
        // Beside a body still moving it is left awake, to settle as Havok has it.
        if (apStill)
            DeactivateIsland(*pBody, apStill, {});
        return true;
    }
    constexpr size_t cSetMotionType = 0x2E;
    using TSetMotionType = bool(bhkNiCollisionObject*, uint32_t aType, bhkWorldObject* apBody, bool aActivate);
    auto* const* pVtable = *reinterpret_cast<TSetMotionType***>(&aCollision);
    pVtable[cSetMotionType](&aCollision, aMotion, pWorldObject, true);
    if (!pBody->IsDynamic())
        return false;
    SetVelocities(*pWorldObject, acLinearVelocity, acAngularVelocity);
    return true;
}

TESObjectREFR* FindCollidableRef(const void* apCollidable) noexcept
{
    ENGINE_FUNCTION(s_findCollidableRef, 26003);
    return s_findCollidableRef(apCollidable);
}

TESObjectREFR* ReferenceOf(const hkpRigidBody& acBody) noexcept
{
    return FindCollidableRef(&acBody.collidable);
}
