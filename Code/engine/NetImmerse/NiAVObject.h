#pragma once

#include <NetImmerse/NiObjectNET.h>

struct BSFixedString;

struct NiAVObject : NiObjectNET
{
    ~NiAVObject() override;

    virtual void sub_25(); // 25-29: UpdateControllers ... SetDefaultMaterialNeedsUpdateFlag (CommonLibSSE-NG)
    virtual void sub_26();
    virtual void sub_27();
    virtual void sub_28();
    virtual void sub_29();
    virtual NiAVObject* GetByName(const BSFixedString& acName); // 2A, GetObjectByName

    // Its world transforms, children and bounds from its local transform (NiAVObject::Update, 70251).
    void Update(uint32_t aFlags = 0) noexcept;
    // NiAVObject::SetMotionType (77866): its bodies' motion type (hkpMotion::MotionType), its children's with aRecurse.
    bool SetMotionType(uint32_t aMotionType, bool aRecurse, bool aForce, bool aAllowActivate) noexcept;

    // Rotation (row-major), position and scale, relative to the parent (local) or the world (CommonLibSSE-NG).
    struct Transform
    {
        float rotate[3][3]; // 00
        NiPoint3 translate; // 24
        float scale;        // 30
    };

    struct NiNode* parent;                      // 30
    uint32_t parentIndex;                       // 38
    uint32_t unk3C;
    struct bhkNiCollisionObject* collisionObject; // 40, its physics (NiPointer)
    Transform local; // 48
    Transform world; // 7C
    Transform previousWorld; // B0, temporal rendering (CommonLibSSE-NG, UpdateWorldData 70539)
    struct Bound
    {
        NiPoint3 center;
        float radius;
    } worldBound; // E4
    uint32_t flags; // F4, kHidden 1 (CommonLibSSE-NG NiAVObject::Flag)
    // flags: culled this frame (HighActorCuller 40335); then the actor's graph is not posed (38054).
    static constexpr uint32_t kNotVisible = 1u << 20;
    static constexpr uint32_t kHidden = 1u; // app culled: not drawn, nor its children (CommonLib SetAppCulled)
    struct TESObjectREFR* userData; // F8
    float fadeAmount; // 100
    uint32_t lastUpdatedFrame; // 104, UpdateWorldData 70539
    uint8_t pad108[8];
};

static_assert(sizeof(NiAVObject::Transform) == 0x34);
static_assert(offsetof(NiAVObject, collisionObject) == 0x40);
static_assert(offsetof(NiAVObject, local) == 0x48);
static_assert(offsetof(NiAVObject, world) == 0x7C);
static_assert(offsetof(NiAVObject, previousWorld) == 0xB0);
static_assert(offsetof(NiAVObject, flags) == 0xF4);
static_assert(offsetof(NiAVObject, lastUpdatedFrame) == 0x104);
static_assert(sizeof(NiAVObject) == 0x110);
