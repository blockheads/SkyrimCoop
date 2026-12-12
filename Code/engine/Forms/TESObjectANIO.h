#pragma once

#include <Forms/TESForm.h>

// 43577 compares this field by pooled pointer (docs/re/systems/animation-objects.md).
struct TESObjectANIO : TESForm
{
    uint8_t pad20[0x60 - sizeof(TESForm)]{};
    BSFixedString unloadEventName;
};
static_assert(offsetof(TESObjectANIO, unloadEventName) == 0x60);
static_assert(sizeof(TESObjectANIO) == 0x68);
