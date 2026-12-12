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

struct SpellItem;
struct BGSEntryPointFunctionData
{
    virtual ~BGSEntryPointFunctionData();
    [[nodiscard]] virtual uint32_t GetType() const = 0;
};
struct BGSEntryPointFunctionDataSpellItem : BGSEntryPointFunctionData
{
    static constexpr uint32_t kType = 5;
    SpellItem* spell;
};
static_assert(offsetof(BGSEntryPointFunctionDataSpellItem, spell) == 0x08);

struct BGSEntryPointPerkEntry : BGSPerkEntry
{
    static constexpr uint8_t kSelectSpell = 10;
    uint8_t point;
    uint8_t function;
    uint8_t pad12[6];
    BGSEntryPointFunctionData* data;
};
static_assert(offsetof(BGSEntryPointPerkEntry, point) == 0x10);
static_assert(offsetof(BGSEntryPointPerkEntry, function) == 0x11);
static_assert(offsetof(BGSEntryPointPerkEntry, data) == 0x18);

struct BGSPerk : TESForm
{
    uint8_t pad20[0x52 - sizeof(TESForm)];
    uint8_t ranks;
    uint8_t pad53[0x60 - 0x53];
    GameArray<BGSPerkEntry*> entries;
    BGSPerk* next;
};
static_assert(offsetof(BGSPerk, ranks) == 0x52);
static_assert(offsetof(BGSPerk, entries) == 0x60);
static_assert(sizeof(BGSPerk) == 0x80);
