#pragma once

#include <NetImmerse/NiObject.h>

struct NiObjectNET : NiObject
{
    ~NiObjectNET() override;

    const char* name; // 10, a BSFixedString's data (CommonLibSSE-NG)
    uint8_t unk18[0x18];
};

static_assert(offsetof(NiObjectNET, name) == 0x10);
