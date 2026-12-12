#pragma once
#include <cstdint>

namespace Coop
{
// A local form and, when present, the engine handle that also has to resolve to it.
struct ObjectAddress
{
    uint32_t form{};
    uint32_t handle{};
    bool operator==(const ObjectAddress&) const = default;
};
} // namespace Coop
