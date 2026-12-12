#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace Engine
{
// Resolve once at installation. A changed site never classifies an unrelated call.
[[nodiscard]] const void* CallReturn(uint32_t aCaller, ptrdiff_t aOffset, uint32_t aTarget);
[[nodiscard]] const void* VirtualReturn(uint32_t aCaller, ptrdiff_t aOffset, std::span<const uint8_t> aInstruction);
} // namespace Engine
