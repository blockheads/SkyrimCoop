#pragma once
#include <cstdint>

namespace Coop
{
// A form defined by a loaded plugin has a stable id across games with the same load order.
[[nodiscard]] constexpr bool IsFileForm(uint32_t aForm)
{
    return aForm && aForm < 0xff000000;
}
} // namespace Coop
