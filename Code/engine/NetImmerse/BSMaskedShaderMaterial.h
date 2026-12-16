#pragma once

#include <NetImmerse/NiPointer.h>
#include <NetImmerse/NiTexture.h>

struct BSMaskedShaderMaterial
{
    const void* vtable;
    uint8_t pad8[0x98];

    NiPointer<NiTexture> renderedTexture; // BSLightingShaderMaterialFacegen::tintTexture (CommonLibSSE-NG)
};

static_assert(offsetof(BSMaskedShaderMaterial, renderedTexture) == 0xA0);
