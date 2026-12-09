#pragma once

#include <Wire/Quantize.h>

#include <glm/vec2.hpp>

// A pitch (x) and heading (y) on the wire: 65536 steps a turn each. Equal: the same on the wire.
struct Rotator2_NetQuantize : glm::vec2
{
    bool operator==(const Rotator2_NetQuantize& acRhs) const noexcept
    {
        return Wire::AngleBits<16>(x) == Wire::AngleBits<16>(acRhs.x) && Wire::AngleBits<16>(y) == Wire::AngleBits<16>(acRhs.y);
    }
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::Angle<16>(x), Wire::Angle<16>(y)); }
};
