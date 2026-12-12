#pragma once

#include <Forms/TESForm.h>
#include <Primitives.h>

// 23822 chooses entries by the zero-based rank at +08. Skyrim checks their type and priority.
struct BGSPerkEntry
{
    void** vtable;
    uint8_t rank;
    uint8_t pad09[7];
};
static_assert(offsetof(BGSPerkEntry, rank) == 0x08);

struct BGSPerk : TESForm
{
    uint8_t pad20[0x60 - sizeof(TESForm)];
    GameArray<BGSPerkEntry*> entries;
    BGSPerk* next;
};
static_assert(offsetof(BGSPerk, entries) == 0x60);
static_assert(sizeof(BGSPerk) == 0x80);
