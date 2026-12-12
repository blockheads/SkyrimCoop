#pragma once
#include <cstddef>
#include <cstdint>

namespace Coop::Native
{
struct ClipStatus
{
    size_t pending{};
    size_t detached{};
    uint64_t oldestMs{};
};
} // namespace Coop::Native
