#pragma once

#include <Unknwn.h>
#include <cstddef>
#include <cstdint>

// A texture's Direct3D objects (CommonLibSSE-NG NiTexture::RendererData), counted by 77321 and 77322.
struct Ni2DBuffer
{
    IUnknown* texture;      // 00
    IUnknown* unk08;        // 08
    IUnknown* resourceView; // 10
    uint8_t unk18[0x8];     // 18
    volatile long references; // 20
    uint32_t unk24;         // 24
};

static_assert(offsetof(Ni2DBuffer, resourceView) == 0x10);
static_assert(offsetof(Ni2DBuffer, references) == 0x20);
static_assert(sizeof(Ni2DBuffer) == 0x28);
