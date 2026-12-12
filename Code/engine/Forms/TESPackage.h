#pragma once

#include "Forms/TESForm.h"
#include <Components/TESCondition.h>

struct TESObjectREFR;
struct TESQuest;
struct PackageContext
{
    TESObjectREFR* actor;
    TESQuest* quest;
};
static_assert(sizeof(PackageContext) == 0x10);

// Type 0 stores a specific reference handle at +8 (PackageTarget__SetReference 0x1404A5C40).
struct PackageTarget
{
    uint8_t targetType; // 00
    uint8_t pad1[7];
    uint32_t handle; // 08 for type 0 (the union's object pointer for others)
    uint32_t pad0C;
    int32_t value;   // 10
    uint32_t pad14;
};
static_assert(offsetof(PackageTarget, handle) == 0x8);
static_assert(sizeof(PackageTarget) == 0x18);

struct TESPackage : TESForm
{
    // PACKAGE_TYPE (CommonLib).
    static constexpr uint8_t kDoNothing = 27;
    static constexpr uint8_t kStealWarning = 34; // StartStealWarning 37556

    uint32_t packFlags{}; // 20, PKDT (CommonLib packData)
    uint8_t packType{};   // 24
    uint8_t unk25[0x40 - 0x25]{};
    PackageTarget* packTarget{}; // 40 (CommonLib packTarg)
    uint8_t unk48[0x60 - 0x48]{};
    TESCondition packConditions; // 60, 29619
    uint8_t unk68[0xD8 - 0x68]{};
    int32_t ePROCEDURE_TYPE{};
    uint32_t uiRefCount{};
};

static_assert(offsetof(TESPackage, packType) == 0x24);
static_assert(offsetof(TESPackage, packTarget) == 0x40);
static_assert(offsetof(TESPackage, packConditions) == 0x60);
static_assert(offsetof(TESPackage, ePROCEDURE_TYPE) == 0xD8);
static_assert(sizeof(TESPackage) == 0xE0);
