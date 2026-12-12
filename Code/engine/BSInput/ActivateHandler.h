#pragma once
#include <cstddef>
#include <cstdint>

// ActivateHandler::ProcessButton (42420) sets pending on the press and attempts a hold at most once.
struct ActivateHandler
{
    uint8_t pad00[0x18];
    bool pending;
    bool attempted;
};
static_assert(offsetof(ActivateHandler, pending) == 0x18);
static_assert(offsetof(ActivateHandler, attempted) == 0x19);
