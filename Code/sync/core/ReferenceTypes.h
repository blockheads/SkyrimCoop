#pragma once
#include <cstdint>

namespace Coop
{
// A form defined by a loaded plugin has a stable id across games with the same load order.
[[nodiscard]] constexpr bool IsFileForm(uint32_t aForm)
{
    return aForm && aForm < 0xff000000;
}

// A local form and, when present, the engine handle that also has to resolve to it.
struct ObjectAddress
{
    uint32_t form{};
    uint32_t handle{};
    bool operator==(const ObjectAddress&) const = default;
};
} // namespace Coop
