#pragma once

#include <Wire/Quantize.h>

#include <glm/vec3.hpp>

// A position on the wire: quarter units, x and y over 22 bits (±524288), z over 20 (±131072). Whole units made a
// walking copy step unevenly (docs/design/copy-clock.md, "Measuring smoothness"). Equal: the same on the wire.
struct Vector3_NetQuantize : glm::vec3
{
    static constexpr float kScale = 4.f;

    Vector3_NetQuantize() = default;
    Vector3_NetQuantize& operator=(const glm::vec3& acRhs) noexcept
    {
        glm::vec3::operator=(acRhs);
        return *this;
    }

    bool operator==(const Vector3_NetQuantize& acRhs) const noexcept
    {
        return Wire::FixedBits<22>(x, kScale) == Wire::FixedBits<22>(acRhs.x, kScale) && Wire::FixedBits<22>(y, kScale) == Wire::FixedBits<22>(acRhs.y, kScale) &&
               Wire::FixedBits<20>(z, kScale) == Wire::FixedBits<20>(acRhs.z, kScale);
    }
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::Fixed<22>(x, kScale), Wire::Fixed<22>(y, kScale), Wire::Fixed<20>(z, kScale)); }
};
