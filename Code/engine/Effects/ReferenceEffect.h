#pragma once

struct TESForm;
struct NiAVObject;
struct TESObjectCELL;

// The temp effects ProcessLists keeps for magic: an effect shader or an art object played on a reference
// (1.6.1170, layouts from CommonLibSSE-NG). They are NiObjects: use Cast<> to tell them apart.
struct BSTempEffect
{
    // The effect shader or art object it plays, null for any other.
    [[nodiscard]] const TESForm* Shown() const noexcept;

    uint8_t pad0[0x10];
    float lifetime;
    uint8_t pad14[0x18 - 0x14];
    TESObjectCELL* pCell; // 18 - its target's cell when made: that cell's unload clears it (41388, 41462)
    float age;
    uint8_t pad24[0x30 - 0x24];
};

// What plays a reference effect: an active effect, a script's VisualEffect, the sky (CommonLibSSE-NG).
struct ReferenceEffectController
{
    virtual ~ReferenceEffectController();

    virtual void sub_01();
    virtual void sub_02();
    virtual void sub_03();
    virtual void sub_04();
    virtual void sub_05();
    virtual void sub_06();
    virtual void sub_07();
    virtual void sub_08();
    virtual void sub_09();
    virtual void sub_0A();
    virtual void sub_0B();
    virtual void sub_0C();
    virtual void sub_0D();
    virtual void sub_0E();
    virtual void sub_0F();
    virtual void sub_10();
    virtual void sub_11();
    virtual void sub_12();
    virtual void sub_13();
    virtual void sub_14();
    virtual void sub_15();
    virtual void sub_16();
    virtual void sub_17();
    virtual void sub_18();
    virtual void sub_19();
    // 1A: plays at the camera, not on its reference (OwnedCameraEffectController, SkyEffectController)
    virtual bool EffectAttachesToCamera();
};

struct OwnedCameraEffectController : ReferenceEffectController
{
    uint8_t pad08[0x30 - 0x08];
    bool rotate;
};

struct ReferenceEffect : BSTempEffect
{
    ReferenceEffectController* pController; // 30
    uint32_t hTarget;    // 38 - the reference it plays on
    uint32_t hAimTarget; // 3C
    bool bFinished;      // 40 - stopping sets it; the effect then fades out and leaves the list
    bool ownController;
    uint8_t pad42[0x48 - 0x42];
};

struct ModelReferenceEffect : ReferenceEffect
{
    uint8_t pad48[0xB8 - 0x48];
    TESForm* pArtObject;     // B8 - BGSArtObject
    void* pCloneTask;        // C0 - the art's model while it loads
    NiAVObject* pArtObject3D; // C8 - the art's model, once loaded
    uint32_t uiFlags;        // D0 - 1 attached, 2 third person
    uint32_t padD4;
};

struct ShaderReferenceEffect : ReferenceEffect
{
    uint8_t pad48[0x108 - 0x48];
    TESForm* pEffectShader; // 108 - TESEffectShader
};

static_assert(offsetof(BSTempEffect, lifetime) == 0x10);
static_assert(offsetof(BSTempEffect, pCell) == 0x18);
static_assert(offsetof(BSTempEffect, age) == 0x20);
static_assert(offsetof(ReferenceEffect, ownController) == 0x41);
static_assert(offsetof(ReferenceEffect, hAimTarget) == 0x3c);
static_assert(offsetof(OwnedCameraEffectController, rotate) == 0x30);
static_assert(offsetof(ReferenceEffect, hTarget) == 0x38);
static_assert(offsetof(ReferenceEffect, bFinished) == 0x40);
static_assert(offsetof(ModelReferenceEffect, pArtObject) == 0xB8);
static_assert(offsetof(ModelReferenceEffect, pArtObject3D) == 0xC8);
static_assert(sizeof(ModelReferenceEffect) == 0xD8);
static_assert(offsetof(ShaderReferenceEffect, pEffectShader) == 0x108);
