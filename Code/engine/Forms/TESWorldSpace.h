#pragma once

#include <Forms/TESForm.h>

#include <Components/TESFullName.h>
#include <Forms/TESObjectCELL.h>

struct TESWorldSpace : TESForm
{
    // aX and aY are coordinates, not positions
    TESObjectCELL* LoadCell(int32_t aXCoordinate, int32_t aYCoordinate) noexcept;
    // Its sky cell (20543), made on first ask; a child sharing its parent's sky returns the parent's.
    [[nodiscard]] TESObjectCELL* GetSkyCell() noexcept;

    TESFullName fullName;
    uint8_t pad30[0xF8 - 0x30];
    TESObjectCELL* skyCell; // CommonLib TESWorldSpace::skyCell, read by 20543 at 0x140311683
    uint8_t pad100[0x158 - 0x100];
    TESWorldSpace* parentWorld; // CommonLib TESWorldSpace::parentWorld (WNAM)
};

static_assert(offsetof(TESWorldSpace, skyCell) == 0xF8);
static_assert(offsetof(TESWorldSpace, parentWorld) == 0x158);
