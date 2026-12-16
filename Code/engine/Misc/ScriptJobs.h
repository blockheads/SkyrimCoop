#pragma once
#include <cstddef>
#include <cstdint>

namespace GuestScripts
{
struct DelayFunctor
{
    void* pVtable;
    uint32_t refCount;
    uint32_t stackId;
};
static_assert(offsetof(DelayFunctor, stackId) == 0xc && sizeof(DelayFunctor) == 0x10);
} // namespace GuestScripts

// Spell.Cast and RemoteCast queue this job. 55744 reads source and target as reference handles.
struct ScriptCastFunctor
{
    GuestScripts::DelayFunctor job;
    void* spell;
    uint32_t source, target, blame, pad24;
    void* vm;
};
static_assert(offsetof(ScriptCastFunctor, source) == 0x18 && offsetof(ScriptCastFunctor, target) == 0x1c);
static_assert(offsetof(ScriptCastFunctor, blame) == 0x20 && offsetof(ScriptCastFunctor, vm) == 0x28);

// 56101 resolves both handles at execution. Only the prefix of the MoveTo job is read here.
struct ScriptMoveFunctor
{
    GuestScripts::DelayFunctor job;
    uint32_t mover, marker;
    float x, y, z;
    float pitch, roll, yaw;
    bool matchRotation, absolute;
};
static_assert(offsetof(ScriptMoveFunctor, mover) == 0x10 && offsetof(ScriptMoveFunctor, marker) == 0x14);
static_assert(offsetof(ScriptMoveFunctor, x) == 0x18 && offsetof(ScriptMoveFunctor, pitch) == 0x24);
static_assert(offsetof(ScriptMoveFunctor, matchRotation) == 0x30 && offsetof(ScriptMoveFunctor, absolute) == 0x31);

// 56095 reads the recipient handle, item form, count, silent flag and VM in this order.
struct AddItemFunctor
{
    GuestScripts::DelayFunctor job;
    uint32_t destination, item, count;
    bool silent;
    uint8_t pad1D[3];
    void* vm;
};
static_assert(offsetof(AddItemFunctor, destination) == 0x10 && offsetof(AddItemFunctor, item) == 0x14);
static_assert(offsetof(AddItemFunctor, count) == 0x18 && offsetof(AddItemFunctor, silent) == 0x1c);
static_assert(offsetof(AddItemFunctor, vm) == 0x20 && sizeof(AddItemFunctor) == 0x28);

// Filled by 56218, consumed by 56098. CommonLibSSE-NG RemoveItemFunctor.
struct RemoveItemFunctor
{
    GuestScripts::DelayFunctor job;
    uint32_t source, destination, item, count;
    bool silent;
    uint8_t pad21[7];
    void* vm;
};
static_assert(offsetof(RemoveItemFunctor, item) == 0x18 && offsetof(RemoveItemFunctor, count) == 0x1c);
static_assert(offsetof(RemoveItemFunctor, vm) == 0x28 && sizeof(RemoveItemFunctor) == 0x30);

struct TESForm;
struct SkyrimVM;

// 54076 uses only item, reference and VM. See inventory-changes.md.
struct ItemFilter
{
    const void* vtable;
    TESForm* item;
    void* reference;
    SkyrimVM* vm;
};
static_assert(offsetof(ItemFilter, item) == 0x8 && offsetof(ItemFilter, vm) == 0x18);

// 54238 reads these four event arguments synchronously during 104800.
struct ContainerEventArguments
{
    const void* vtable;
    TESForm* item;
    int32_t count;
    void* reference;
    void* container;
    void* vm;
};
static_assert(offsetof(ContainerEventArguments, count) == 0x10 && offsetof(ContainerEventArguments, vm) == 0x28);
