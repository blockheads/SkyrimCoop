#include "Packet.h"
#include "ENetInterface.h"

#include <algorithm>
#include <string>
#include <snappy.h>

namespace Net
{
    namespace
    {
        // Bytes as snappy's chars (any object's bytes may be read as char).
        const char* AsChars(const void* apBytes) noexcept
        {
            return static_cast<const char*>(apBytes);
        }
        char* AsChars(void* apBytes) noexcept
        {
            return static_cast<char*>(apBytes);
        }
    }

    bool Uncompress(const void* apData, size_t aSize, std::vector<uint8_t>& aOut) noexcept
    {
        size_t size = 0;
        if (!snappy::GetUncompressedLength(AsChars(apData), aSize, &size) || size > kMaxUncompressed)
            return false;
        aOut.resize(size);
        return snappy::RawUncompress(AsChars(apData), aSize, AsChars(aOut.data()));
    }

    std::span<const uint8_t> Packet::Compress() noexcept
    {
        if (Bytes.empty() || Bytes.front() != kPayload)
            return Bytes;
        const auto cPayload = Bytes.subspan(1);
        std::string data;
        snappy::Compress(AsChars(cPayload.data()), cPayload.size(), &data);
        if (data.size() >= cPayload.size())
            return Bytes;
        Bytes.front() = kCompressedPayload;
        std::ranges::copy(data, cPayload.begin());
        Bytes = Bytes.first(data.size() + 1);
        return Bytes;
    }
}
