#pragma once

#include <Forms/TESForm.h>
#include <Components/TESFullName.h>

struct TESObjectREFR;

struct TESFaction : TESForm
{
    // TESFaction::SetPlayerEnemy (24505): kPlayerIsEnemy set or cleared, the player's knowledge reset.
    void SetPlayerEnemy(bool aEnemy) noexcept;

    TESFullName fullname;
    uint8_t pad30[0xA0];
    TESObjectREFR* merchantContainer; // 13770, 24495 and 50951
};
static_assert(offsetof(TESFaction, merchantContainer) == 0xD0);
