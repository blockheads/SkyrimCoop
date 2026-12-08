#pragma once

#include <NetImmerse/NiTexture.h>
#include <NetImmerse/Ni2DBuffer.h>

struct NiRenderedTexture : NiTexture
{
    ~NiRenderedTexture() override;

    Ni2DBuffer* buffer;
};
