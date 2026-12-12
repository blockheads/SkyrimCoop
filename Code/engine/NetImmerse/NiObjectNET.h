#pragma once

#include <NetImmerse/NiObject.h>

// 70517 walks the controller chain to remove one exact installation.
struct NiTimeController : NiObject
{
    uint8_t pad10[0x30];
    NiTimeController* next;
};
static_assert(offsetof(NiTimeController, next) == 0x40);

struct NiObjectNET : NiObject
{
    ~NiObjectNET() override;

    const char* name; // 10, a BSFixedString's data (CommonLibSSE-NG)
    NiTimeController* controllers;
    uint8_t unk20[0x10];
};

static_assert(offsetof(NiObjectNET, name) == 0x10);

static_assert(offsetof(NiObjectNET, controllers) == 0x18);
