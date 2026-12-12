#pragma once
#include <cstdint>
#include <memory>

namespace SaveTransfer
{
struct Image;
// Maximum size of the pair exchanged through the session. Also caps each native file read.
inline constexpr uint32_t kMaxSave = 256 * 1024 * 1024;
} // namespace SaveTransfer

namespace Coop
{
using SharedImage = std::shared_ptr<const SaveTransfer::Image>;
} // namespace Coop
