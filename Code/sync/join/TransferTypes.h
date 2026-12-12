#pragma once
#include <cstdint>

namespace SaveTransfer
{
// Maximum size of the pair exchanged through the session. Also caps each native file read.
inline constexpr uint32_t kMaxSave = 256 * 1024 * 1024;
} // namespace SaveTransfer
