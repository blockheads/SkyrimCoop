#pragma once

#include <Primitives.h>
#include <physics/BodyRead.h>

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <cstddef>
#include <cstring>
#include <functional>
#include <utility>
#include <vector>

// A 3D node's physics, as far as reading and moving its bodies (CommonLibSSE-NG bhkNiCollisionObject, bhkWorldObject,
// hkpWorldObject, hkpEntity, hkpMotion, hkMotionState, hkSweptTransform; checked in IDA: hkpEntity::Activate 60849).
struct hkpSimulationIsland
{
    uint8_t pad0[0x32];
    uint8_t marks; // 32: isInActiveIslandsArray (bits 0-1), activeMark (bits 2-3)
    uint8_t pad33[0x60 - 0x33];
    struct hkpRigidBody** entities; // 60: hkInplaceArray<hkpEntity*, 1> m_entities' data (CommonLibSSE-NG)
    int32_t entityCount; // 68: its entities' count (61518 tests it against 2)

    [[nodiscard]] bool IsActive() const noexcept { return (marks >> 2) & 3; }
};
static_assert(offsetof(hkpSimulationIsland, marks) == 0x32);
static_assert(offsetof(hkpSimulationIsland, entities) == 0x60);
static_assert(offsetof(hkpSimulationIsland, entityCount) == 0x68);

struct ahkpWorld;
struct hkpRigidBody;

// hkpLinkedCollidable (CommonLibSSE-NG; read in IDA: hkAgentNnMachine_CreateAgent 64648 appends each new pair to both
// bodies' entries, GetNiObjectFromHavokCollidable 77988 finds the owner by ownerOffset).
struct hkpLinkedCollidable
{
    struct CollisionEntry
    {
        void* agentEntry;                     // 00: hkpAgentNnEntry
        const hkpLinkedCollidable* partner;   // 08
    };

    uint8_t pad0[0x20];
    int8_t ownerOffset;        // 20: its owner (hkpWorldObject) is this far from it
    uint8_t pad21[0x28 - 0x21];
    int8_t broadPhaseType;     // 28: hkpTypedBroadPhaseHandle::type, 1 an entity
    uint8_t pad29[0x2C - 0x29];
    uint32_t collisionFilterInfo; // 2C: layer in the low 7 bits, group the high 16
    uint8_t pad30[0x70 - 0x30];
    CollisionEntry* entries;   // 70: the pairs Havok made with it (AABBs overlap, the filter let them)
    int32_t entryCount;        // 78
    int32_t entryCapacity;     // 7C

    // The rigid body that owns it, none for a phantom.
    [[nodiscard]] const hkpRigidBody* Owner() const noexcept
    {
        return broadPhaseType == 1 ? reinterpret_cast<const hkpRigidBody*>(reinterpret_cast<const uint8_t*>(this) + ownerOffset) : nullptr;
    }
};
static_assert(offsetof(hkpLinkedCollidable, ownerOffset) == 0x20);
static_assert(offsetof(hkpLinkedCollidable, broadPhaseType) == 0x28);
static_assert(offsetof(hkpLinkedCollidable, collisionFilterInfo) == 0x2C);
static_assert(offsetof(hkpLinkedCollidable, entries) == 0x70);
static_assert(sizeof(hkpLinkedCollidable) == 0x80);

struct hkpRigidBody
{
    // hkpMotion::MotionType
    enum MotionType : uint8_t
    {
        kInvalid,
        kDynamic,
        kSphereInertia,
        kBoxInertia,
        kKeyframed,
        kFixed,
        kThinBoxInertia,
        kCharacter,
    };

    uint8_t pad0[0x10];
    ahkpWorld* world; // 10, hkpWorldObject::world: null when out of the physics world
    struct bhkWorldObject* userData; // 18: its bhkRigidBody (HIGGS, PLANCK)
    hkpLinkedCollidable collidable; // 20 (TESHavokUtilities::FindCollidableRef 26003 takes it)
    uint8_t padA0[0x130 - 0xA0];
    hkpSimulationIsland* simulationIsland; // 130
    uint8_t pad138[0x150 - 0x138];
    // 150: its hkpMaxSizeMotion, embedded; called through its vtable (applyPointImpulse 0x14: hkpBoxMotion 61737)
    struct Motion
    {
        void** vtable;
    } motion;
    uint8_t pad158[0x160 - 0x158];
    MotionType motionType;  // 160: motion's type (10)
    // 161, 162: motion's deactivation counters (11, 12): its integrate count and each reference's stillness count
    // (low 7 bits; 0x140B838A0 counts, 60849 zeroes them when it wakes a sleeping island)
    uint8_t deactivationIntegrateCount;
    uint16_t deactivationInactiveFrames[2];
    uint8_t pad166[0x1A0 - 0x166];
    float translation[4];   // 1A0: motionState (20), its transform's translation
    uint8_t pad1B0[0x1D0 - 0x1B0];
    float rotations[2][4];  // 1D0: sweptTransform's rotation0 and rotation1 (x, y, z, w): rotation1 is now
    uint8_t pad1F0[0x230 - 0x1F0];
    float linearVelocity[4];  // 230: motion's (E0)
    float angularVelocity[4]; // 240: (F0)
    // 250: motion's deactivation references (100), high and low frequency: a position, and in w the fastest it went
    // at a check since (0x140B869C0 tests it; 60850 sets HK_REAL_MAX; physics.md, "When an island sleeps")
    float deactivationReference[2][4];

    // Moved by the simulation, not by its node or keyframes.
    [[nodiscard]] bool IsDynamic() const noexcept
    {
        return motionType == kDynamic || motionType == kSphereInertia || motionType == kBoxInertia || motionType == kThinBoxInertia;
    }
    [[nodiscard]] bool IsActive() const noexcept { return simulationIsland && simulationIsland->IsActive(); }
    [[nodiscard]] uint32_t CollisionFilterInfo() const noexcept { return collidable.collisionFilterInfo; }
};

struct bhkWorld;

struct ahkpWorld
{
    uint8_t pad0[0x430];
    bhkWorld* userData; // 430: its bhkWorld
};

struct bhkWorld
{
    uint8_t pad0[0xC598];
    BSReadWriteLock worldLock; // C598 (bhkWorld::HavokWorldEnterWrite 77928)
};

struct bhkWorldObject
{
    uint8_t pad0[0x10];
    hkpRigidBody* referencedObject; // 10, a rigid body's for a bhkRigidBody
};

// A body set off its node (bhkRigidBodyT): its SetPositionAndRotation (78612, vfunc 0x37) puts the Havok body at the
// node's pose times this local offset (read in IDA on 1.7.104, 2026-12-07).
struct bhkRigidBodyT : bhkWorldObject
{
    uint8_t pad18[0x40 - 0x18];
    float localRotation[4];    // 40: x, y, z, w
    float localTranslation[4]; // 50: Havok units
};
static_assert(offsetof(bhkRigidBodyT, localRotation) == 0x40);
static_assert(offsetof(bhkRigidBodyT, localTranslation) == 0x50);

struct NiAVObject;

struct bhkNiCollisionObject
{
    // bhkNiCollisionObject::Flag
    enum Flags : uint16_t
    {
        kActive = 1 << 0,
        kNotify = 1 << 2,
        kSetLocal = 1 << 3,
        kUseVelocity = 1 << 5,
        kReset = 1 << 6,
        kSyncOnUpdate = 1 << 7,
    };

    uint8_t pad0[0x10];
    NiAVObject* sceneObject; // 10, NiCollisionObject's: the node it moves
    uint16_t flags;          // 18
    uint8_t pad1A[0x20 - 0x1A];
    bhkWorldObject* body; // 20 (NiPointer)
};

// An actor bone's collision object (its vtable: ID 239339). Each update (78910) blends the bone between its animation
// and its body by blendStrength; SetMotionType (78912) makes it 0 for a dynamic motion type, 1 otherwise.
struct bhkBlendCollisionObject : bhkNiCollisionObject
{
    float blendStrength; // 28 (CommonLib): 0 the bone follows its body, 1 its body follows the bone
    float unk2C;
    uint32_t motionType; // 30: the motion type 78910 last set
};
static_assert(offsetof(bhkBlendCollisionObject, blendStrength) == 0x28);
static_assert(offsetof(bhkBlendCollisionObject, motionType) == 0x30);

// Every physics body under the 3D comes to a stop (bhkRigidBody::SetLinearVelocity 78089, SetAngularVelocity 78090)
// and stays there: keyframed (NiAVObject::SetMotionType 77866, as Papyrus SetMotionType(Motion_Keyframed)), moved only
// by its reference's position.
void HoldBodies(NiAVObject& aRoot) noexcept;

// Havok's units to the game's (bhkWorld's scale, 0.0142875).
constexpr float cHavokToGame = 1.f / 0.0142875f;

// The rigid bodies under a 3D in their fixed order (docs/design/physics-sync.md, "Body keys"): breadth first, each
// node's collision object's, at most 255.
[[nodiscard]] std::vector<bhkWorldObject*> RigidBodiesOf(NiAVObject& aRoot) noexcept;
// Their collision objects, in the same order.
[[nodiscard]] std::vector<bhkNiCollisionObject*> CollisionObjectsOf(NiAVObject& aRoot) noexcept;

// Its node, children included, to where its body is now: the engine's own write for a dynamic body (the collision
// object's vfunc 0x2B, bhkCollisionObject 0x140E972C0, through 78382), which a keyframed body never gets; kSetLocal on
// for it (a keyframed body's collision object has it off: 78182).
void FollowBody(bhkNiCollisionObject& aCollision) noexcept;
// FollowBody only when the engine left its node behind (BodyPrediction::NodeLeftBehind): a sleeping island's 3D leaves
// the cell's DynamicNode (25850) and a wake may not put it back (physics.md). True when it wrote.
bool FollowLeftBehind(bhkNiCollisionObject& aCollision) noexcept;
// A node's world pose, its rotation (row-major) as a quaternion as a body reads.
[[nodiscard]] std::pair<glm::vec3, glm::quat> NodePose(const NiAVObject& acNode) noexcept;

// A rigid body's read (sync/physics/BodyRead.h), under its world's read lock.
[[nodiscard]] bool ReadBody(const bhkWorldObject& acBody, BodyRead& aRead) noexcept;

// Put there exactly, keyframed unless aSimulated (a ragdoll keeps its dynamic motion), moving so: its own
// SetPositionAndRotation (78082, which takes the lock), then 78089, 78090. Each frame for a body played back: a
// keyframe toward a pose over the frame's time (applyHardKeyFrame) overshoots when Havok's step is longer.
bool PlaceBody(bhkWorldObject& aBody, const glm::vec3& acPosition, const glm::quat& acRotation, const glm::vec3& acLinearVelocity = {},
               const glm::vec3& acAngularVelocity = {}, bool aSimulated = false) noexcept;
// Moving so, simulated as it is: woken, its velocities set (78089, 78090 take the world's write lock). A copy's ragdoll
// body is steered so each update, which its ragdoll driver keeps (Find in BodyBridge).
bool SteerBody(bhkWorldObject& aBody, const glm::vec3& acLinearVelocity, const glm::vec3& acAngularVelocity) noexcept;
// Puts a dynamic body to sleep with its whole island (60850, 61523) when the rest of it is still and none is one
// acKeepsAwake names; whether it sleeps now (docs/re/systems/physics.md, "A pile sleeps together"). acOwnMotion: bodies
// whose motion does not count (a copy's ragdoll's own, pushed by their joints as they settle).
bool SleepBody(bhkWorldObject& aBody, const std::function<bool(const bhkWorldObject*)>& acKeepsAwake,
               const std::function<bool(const bhkWorldObject*)>& acOwnMotion = {}) noexcept;
// Its mass (hkpMotion::getMass 60959 on its motion); 0 for a keyframed or fixed body.
[[nodiscard]] float BodyMass(const bhkWorldObject& acBody) noexcept;
// Every collidable Havok paired with it (its collision entries: bodies of any motion, phantoms), with its filter info
// and owner (none for a phantom), read under the world's read lock.
struct CollisionPartner
{
    uint32_t Filter{};
    const hkpRigidBody* pOwner{};
};
[[nodiscard]] std::vector<CollisionPartner> CollisionPartnersOf(const bhkWorldObject& acBody) noexcept;
// The dynamic bodies Havok paired with it (its collidable's collision entries), read under the world's read lock.
[[nodiscard]] std::vector<const hkpRigidBody*> TouchingOf(const bhkWorldObject& acBody) noexcept;
// Keyframed and moving so: Havok carries it over the next step (swept, pushing what it meets at that speed), where
// placing it each frame (60898) starts its contacts over every frame.
bool SteerKeyframed(bhkWorldObject& aBody, const glm::vec3& acLinearVelocity, const glm::vec3& acAngularVelocity) noexcept;
// Its collision group (filter info's high 16 bits) set, and its world told (bhkWorldObject::UpdateCollisionFilter
// 77794); the group it had, none if it is not in a world.
std::optional<uint16_t> SetBodyGroup(bhkWorldObject& aBody, uint16_t aGroup) noexcept;
// COL_LAYER kNonCollidable: meets nothing.
inline constexpr uint8_t kNonCollidableLayer = 15;
// Its collision layer (filter info's low 7 bits) set, its world told as SetBodyGroup; false if it is not in a world.
bool SetBodyLayer(bhkWorldObject& aBody, uint8_t aLayer) noexcept;
// Simulated again as aMotion (the type it had before it was keyframed), moving so: through its collision object
// (bhkCollisionObject::SetMotionType 78182, vfunc 0x2E), which sets kSetLocal back for a dynamic body, then 78089,
// 78090; aAsleep: still, never woken (hkpRigidBody::setMotionType 60908 not activating; hkpEntity::deactivate 60850)
// until something touches it.
bool FreeBody(bhkNiCollisionObject& aCollision, hkpRigidBody::MotionType aMotion, const glm::vec3& acLinearVelocity = {},
              const glm::vec3& acAngularVelocity = {}, bool aAsleep = false) noexcept;

// What a contact listener hears (hkpContactPointEvent; contactPointCallback 63092).
struct hkpContactPointEvent
{
    uint8_t pad0[0x8];
    const hkpRigidBody* bodies[2]; // 08
};
static_assert(offsetof(hkpContactPointEvent, bodies) == 0x8);

// BSRagdollContactListenerModifier's hkpContactListener, at +0x50 of the modifier.
struct BSRagdollContactListener
{
    uint8_t pad0[0x20];
    bool triggered; // 20, modifier +0x70: Modify sends its event
};
static_assert(offsetof(BSRagdollContactListener, triggered) == 0x20);

struct TESObjectREFR;
// TESHavokUtilities::FindCollidableRef (26003): the reference a collidable (hkpCollidable) belongs to, or null.
[[nodiscard]] TESObjectREFR* FindCollidableRef(const void* apCollidable) noexcept;
// The reference a body belongs to (TESHavokUtilities::FindCollidableRef 26003), none for the world's own.
[[nodiscard]] TESObjectREFR* ReferenceOf(const hkpRigidBody& acBody) noexcept;

static_assert(offsetof(hkpSimulationIsland, marks) == 0x32);
static_assert(offsetof(hkpRigidBody, world) == 0x10);
static_assert(offsetof(hkpRigidBody, userData) == 0x18);
static_assert(offsetof(hkpRigidBody, collidable) == 0x20);
static_assert(offsetof(hkpRigidBody, simulationIsland) == 0x130);
static_assert(offsetof(hkpRigidBody, motion) == 0x150);
static_assert(offsetof(hkpRigidBody, motionType) == 0x160);
static_assert(offsetof(hkpRigidBody, translation) == 0x1A0);
static_assert(offsetof(hkpRigidBody, rotations) == 0x1D0);
static_assert(offsetof(hkpRigidBody, linearVelocity) == 0x230);
static_assert(offsetof(hkpRigidBody, angularVelocity) == 0x240);
static_assert(offsetof(hkpRigidBody, deactivationIntegrateCount) == 0x161);
static_assert(offsetof(hkpRigidBody, deactivationInactiveFrames) == 0x162);
static_assert(offsetof(hkpRigidBody, deactivationReference) == 0x250);
static_assert(offsetof(ahkpWorld, userData) == 0x430);
static_assert(offsetof(bhkWorld, worldLock) == 0xC598);
static_assert(offsetof(bhkWorldObject, referencedObject) == 0x10);
static_assert(offsetof(bhkNiCollisionObject, sceneObject) == 0x10);
static_assert(offsetof(bhkNiCollisionObject, flags) == 0x18);
static_assert(offsetof(bhkNiCollisionObject, body) == 0x20);
