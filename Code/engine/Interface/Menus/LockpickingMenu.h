#pragma once

#include <Interface/IMenu.h>
#include <RuntimeVersion.h>

// LockpickingMenu (read in IDA): ProcessMessage 51950 tests built3D, Build3D 51960 sets it.
struct LockpickingMenu : IMenu
{
    [[nodiscard]] static TESObjectREFR*& Target() noexcept; // 406271: the reference being picked
    uint8_t pad30[0x108 + SkyrimRuntime::LockpickShift - sizeof(IMenu)];
    bool built3D;
};
static_assert(offsetof(LockpickingMenu, built3D) == 0x108 + SkyrimRuntime::LockpickShift);
