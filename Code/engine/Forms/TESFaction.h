#pragma once

#include <Forms/TESForm.h>
#include <Components/TESFullName.h>

struct PackageLocation;
struct TESObjectREFR;

struct TESFaction : TESForm
{
    // TESFaction::SetPlayerEnemy (24505): kPlayerIsEnemy set or cleared, the player's knowledge reset.
    void SetPlayerEnemy(bool aEnemy) noexcept;

    TESFullName fullname;
    uint8_t pad30[0x7C];
    int32_t vendorRadius; // 13770: around a vendorLocation that names a reference
    uint8_t padB0[0x8];
    PackageLocation* vendorLocation;
    uint8_t padC0[0x10];
    TESObjectREFR* merchantContainer; // 13770, 24495 and 50951
};
static_assert(offsetof(TESFaction, vendorRadius) == 0xAC);
static_assert(offsetof(TESFaction, vendorLocation) == 0xB8);
static_assert(offsetof(TESFaction, merchantContainer) == 0xD0);
