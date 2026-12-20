#pragma once

#include <Forms/TESForm.h>

// A visual effect form (RFCT): what VisualEffect.Play (55308) reads (CommonLibSSE-NG BGSReferenceEffect).
struct BGSReferenceEffect : TESForm
{
    enum Flags : uint32_t
    {
        kAttachToCamera = 1 << 1,
        kInheritRotation = 1 << 2
    };
    TESForm* artObject;    // 20
    TESForm* effectShader; // 28
    uint32_t flags;        // 30
    uint32_t pad34;
};
static_assert(offsetof(BGSReferenceEffect, artObject) == 0x20);
static_assert(offsetof(BGSReferenceEffect, effectShader) == 0x28);
static_assert(offsetof(BGSReferenceEffect, flags) == 0x30);
static_assert(sizeof(BGSReferenceEffect) == 0x38);
