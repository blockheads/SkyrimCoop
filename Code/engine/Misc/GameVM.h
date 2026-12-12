#pragma once

#include <Misc/BSScript.h>
#include <RuntimeVersion.h>
#include <cstddef>

// A script's OnGainLOS / OnLostLOS registration (CommonLibSSE SkyrimVM::LOSDataEvent; 54037 reads it, read in IDA).
struct LosRegistration
{
    uint32_t refCount;
    uint32_t pad04;
    uint64_t handle;    // the script's
    uint32_t viewer;    // form ids
    uint32_t target;
    uint32_t kind;      // 0 gain, 1 lost, 2 both
    uint32_t lastState; // 1 seen, 2 not, 0 never polled
};
static_assert(offsetof(LosRegistration, viewer) == 0x10 && offsetof(LosRegistration, lastState) == 0x1C && sizeof(LosRegistration) == 0x20);

// 56154 fills the handle before calling 53955. 56116 passes it by address to lookup.
struct DeleteFunctor
{
    void* vtable;
    uint32_t refCount;
    uint32_t stackId;
    uint32_t handle;
    uint32_t pad;
    BSScript::IVirtualMachine* vm;
};
static_assert(offsetof(DeleteFunctor, stackId) == 0xC && offsetof(DeleteFunctor, handle) == 0x10);
static_assert(offsetof(DeleteFunctor, vm) == 0x18 && sizeof(DeleteFunctor) == 0x20);

// Form.RegisterFor[Single]Update[GameTime] (53937 and 53939). One entry per handle per clock.
struct VmUpdate
{
    uint32_t refCount{};
    bool once{};
    uint8_t pad[3]{};
    uint32_t due{}, interval{};
    uint64_t handle{};
};
static_assert(sizeof(VmUpdate) == 0x18 && offsetof(VmUpdate, once) == 4 && offsetof(VmUpdate, due) == 8 &&
              offsetof(VmUpdate, interval) == 0xc && offsetof(VmUpdate, handle) == 0x10);

struct VmUpdateHeap
{
    VmUpdate** entries{};
    uint32_t capacity{}, pad{}, count{}, padCount{};
};
static_assert(sizeof(VmUpdateHeap) == 0x18 && offsetof(VmUpdateHeap, count) == 0x10);

struct SkyrimVM
{
    virtual ~SkyrimVM();

    static SkyrimVM* Get();

    uint8_t pad8[0x200 + SkyrimRuntime::VmShift - 0x8]{};
    BSScript::IVirtualMachine* virtualMachine{};
    uint8_t pad208[0x680 - 0x208]{};
    bool isFrozen{}; // ProcessRegisteredUpdates (53926), CommonLibSSE SkyrimVM::isFrozen.
    uint8_t pad681[3]{};
    BSSpinLock clockLock{};
    uint32_t pad68c{};
    uint32_t milliseconds{}; // 54034
    uint32_t pad694{};
    uint32_t gameTicks{}; // 54036, 1000 per game day
    uint8_t pad69c[0x6F8 - 0x69C]{};
    // CommonLibSSE queuedLOSEventChecks: a BSTArray of LosRegistration pointers (54037).
    LosRegistration** losRegistrations{};
    uint32_t losCapacity{};
    uint32_t pad{};
    uint32_t losCount{};
    uint32_t padCount{};
    uint32_t losIndex{};
    BSSpinLock updatesLock{};
    uint32_t pad71c{};
    VmUpdateHeap realUpdates{}, gameUpdates{};
};

static_assert(offsetof(SkyrimVM, virtualMachine) == 0x200 + SkyrimRuntime::VmShift);
static_assert(offsetof(SkyrimVM, isFrozen) == 0x680 + SkyrimRuntime::VmShift);
static_assert(offsetof(SkyrimVM, losRegistrations) == 0x6F8 + SkyrimRuntime::VmShift && offsetof(SkyrimVM, losCount) == 0x708 + SkyrimRuntime::VmShift);

static_assert(offsetof(SkyrimVM, losIndex) == 0x710 + SkyrimRuntime::VmShift);

static_assert(offsetof(SkyrimVM, clockLock) == 0x684 + SkyrimRuntime::VmShift &&
              offsetof(SkyrimVM, milliseconds) == 0x690 + SkyrimRuntime::VmShift &&
              offsetof(SkyrimVM, gameTicks) == 0x698 + SkyrimRuntime::VmShift);
static_assert(offsetof(SkyrimVM, updatesLock) == 0x714 + SkyrimRuntime::VmShift &&
              offsetof(SkyrimVM, realUpdates) == 0x720 + SkyrimRuntime::VmShift &&
              offsetof(SkyrimVM, gameUpdates) == 0x738 + SkyrimRuntime::VmShift);

using GameVM = SkyrimVM;
