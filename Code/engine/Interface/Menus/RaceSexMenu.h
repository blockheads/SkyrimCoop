#pragma once

#include <Interface/IMenu.h>

// RaceSexMenu (CommonLibSSE-NG RUNTIME_DATA +0x40). ProcessMessage 52345 fills the sliders from kUpdate.
struct RaceSexMenu : IMenu
{
    uint8_t pad30[0x19E - sizeof(IMenu)];
    bool slidersPending; // set by the constructor 52344, cleared after LoadSliders 52409
    uint8_t pad19F;
    bool slidersHeld; // 52345 leaves the sliders alone while set
};
static_assert(offsetof(RaceSexMenu, slidersPending) == 0x19E);
static_assert(offsetof(RaceSexMenu, slidersHeld) == 0x1A0);
