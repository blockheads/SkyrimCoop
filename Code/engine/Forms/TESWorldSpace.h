#pragma once

#include <Forms/TESForm.h>

#include <Components/TESFullName.h>
#include <Forms/TESObjectCELL.h>

struct TESWorldSpace : TESForm
{
    // aX and aY are coordinates, not positions
    TESObjectCELL* LoadCell(int32_t aXCoordinate, int32_t aYCoordinate) noexcept;
    // The cell at a grid in its cell map (13641), never loaded: null when it has none yet.
    [[nodiscard]] TESObjectCELL* FindCellAt(int32_t aXCoordinate, int32_t aYCoordinate) noexcept;

    TESFullName fullName;
    uint8_t pad30[0xF8 - 0x30];
    TESObjectCELL* skyCell; // CommonLib TESWorldSpace::skyCell: its high flyers (20543 reads +0xF8)
    uint8_t pad100[0x158 - 0x100];
    TESWorldSpace* parentWorld; // CommonLib TESWorldSpace::parentWorld (WNAM)
};

static_assert(offsetof(TESWorldSpace, skyCell) == 0xF8);
static_assert(offsetof(TESWorldSpace, parentWorld) == 0x158);
