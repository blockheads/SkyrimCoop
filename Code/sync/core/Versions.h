#pragma once

#include <cstdint>
#include <string>

// Versions packed as SKSE packs them (GameVersions): major << 24 | minor << 16 | build << 4 | sub.
namespace Versions
{
[[nodiscard]] constexpr uint32_t Pack(uint32_t aMajor, uint32_t aMinor, uint32_t aBuild) noexcept
{
    return ((aMajor & 0xFF) << 24) | ((aMinor & 0xFF) << 16) | ((aBuild & 0xFFF) << 4);
}

// "1.6.1170", from a packed version.
[[nodiscard]] inline std::string Format(uint32_t aPacked) noexcept
{
    std::string text = std::to_string(aPacked >> 24) + "." + std::to_string((aPacked >> 16) & 0xFF) + "." + std::to_string((aPacked >> 4) & 0xFFF);
    if (aPacked & 0xF)
        text += "." + std::to_string(aPacked & 0xF);
    return text;
}
} // namespace Versions
