#pragma once
#include <cstdint>

namespace Coop
{
enum class PlacementResult : uint8_t
{
    Busy,
    Unavailable,
    Issued
};
} // namespace Coop
