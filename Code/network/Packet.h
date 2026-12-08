#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace Net
{
    // Above any real message (a player record's blobs go to 16 MB less a byte), below enet's 32 MB packet.
    inline constexpr size_t kMaxUncompressed = 16u << 20;

    // A compressed payload into aOut; false when broken or when its header claims more than kMaxUncompressed.
    [[nodiscard]] bool Uncompress(const void* apData, size_t aSize, std::vector<uint8_t>& aOut) noexcept;

    // A message's bytes to send, its packet type first (ENetInterface.h's kPayload for a message).
    struct Packet
    {
        std::span<uint8_t> Bytes;

        // A payload snappy-compressed in place when that makes it smaller: the bytes to send.
        std::span<const uint8_t> Compress() noexcept;
    };
}
