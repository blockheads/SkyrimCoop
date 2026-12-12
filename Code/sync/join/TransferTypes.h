#pragma once
#include <cstdint>
#include <future>
#include <memory>

namespace SaveTransfer
{
struct Image;
struct Stream;
// Maximum size of the pair exchanged through the session. Also caps each native file read.
inline constexpr uint32_t kMaxSave = 256 * 1024 * 1024;
} // namespace SaveTransfer

namespace Coop
{
using SharedImage = std::shared_ptr<const SaveTransfer::Image>;

struct DecodedWorld
{
    SharedImage image;
    bool invalidBase{};
};
// Storage keeps a handle until its worker finishes, even if the current visit ends first.
using PendingImage = std::shared_future<DecodedWorld>;
} // namespace Coop
