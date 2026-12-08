#include "Buffer.h"

#include <array>
#include <bit>

namespace Wire
{
    namespace
    {
        // Whole bytes from the current bit to aCount bits further.
        size_t BytesSpanned(size_t aBitPosition, size_t aCount) noexcept
        {
            return ((aBitPosition & 0x7) + aCount + 7) / 8;
        }

        size_t NextWholeByte(size_t aBitPosition) noexcept
        {
            return (aBitPosition + 7) & ~size_t(0x7);
        }
    }

    // The safe layers' one view of characters as bytes (char and uint8_t: same size, any alignment), no copy.
#pragma clang unsafe_buffer_usage begin
    Buffer::Reader::Reader(std::string_view aBytes) noexcept
        : m_data(reinterpret_cast<const uint8_t*>(aBytes.data()), aBytes.size()) // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
    {
    }
#pragma clang unsafe_buffer_usage end

    bool Buffer::Reader::ReadBits(uint64_t& aDestination, size_t aCount)
    {
        aDestination = 0;

        const auto bitIndex = m_bitPosition & 0x7;
        const auto bytesToRead = BytesSpanned(m_bitPosition, aCount);
        if (bytesToRead + GetBytePosition() > m_data.size())
        {
            m_failed = true;
            return false;
        }

        auto bytes = m_data.subspan(GetBytePosition(), bytesToRead);
        size_t bitsToRead = 0;
        uint64_t endBits = 0;

        // The rest of a partly read byte first.
        if (bitIndex != 0)
        {
            bitsToRead = std::min<size_t>(8 - bitIndex, aCount);
            endBits = (bytes.front() >> bitIndex) & ((1u << bitsToRead) - 1);
            bytes = bytes.subspan(1);
        }

        // Little-endian, as the engine and every player's machine are.
        std::array<uint8_t, sizeof(uint64_t)> whole{};
        std::ranges::copy(bytes, whole.begin());
        aDestination = std::bit_cast<uint64_t>(whole);
        aDestination <<= bitsToRead;
        aDestination |= endBits;

        if (aCount < 64)
            aDestination &= (uint64_t(1) << aCount) - 1;

        m_bitPosition += aCount;
        return true;
    }

    std::optional<std::span<const uint8_t>> Buffer::Reader::Take(size_t aCount) noexcept
    {
        m_bitPosition = NextWholeByte(m_bitPosition);
        if (aCount + GetBytePosition() > m_data.size())
        {
            m_failed = true;
            return std::nullopt;
        }
        const auto cBytes = m_data.subspan(GetBytePosition(), aCount);
        m_bitPosition += aCount * 8;
        return cBytes;
    }

    bool Buffer::Writer::Reserve(size_t aBytes)
    {
        const size_t cNeeded = GetBytePosition() + aBytes;
        if (!m_pBuffer)
            return cNeeded <= m_fixed.size();
        if (cNeeded > m_pBuffer->GetSize())
            m_pBuffer->Resize(m_pBuffer->GetSize() + std::max<size_t>(aBytes, 2048));
        return true;
    }

    bool Buffer::Writer::WriteBits(uint64_t aData, size_t aCount)
    {
        const auto bitIndex = m_bitPosition & 0x7;
        const auto bytesToWrite = BytesSpanned(m_bitPosition, aCount);
        if (!Reserve(bytesToWrite))
            return false;

        auto bytes = Bytes().subspan(GetBytePosition(), bytesToWrite);

        // Fill the rest of a partly written byte first, keeping its written bits.
        if (bitIndex != 0)
        {
            const auto bitsToWrite = std::min<size_t>(8 - bitIndex, aCount);
            const auto cKept = static_cast<uint8_t>(bytes.front() & ((1u << bitIndex) - 1));

            bytes.front() = static_cast<uint8_t>((((aData & 0xFF) & ((1u << bitsToWrite) - 1)) << bitIndex) | cKept);

            bytes = bytes.subspan(1);
            aData >>= bitsToWrite;
        }

        const auto cWhole = std::bit_cast<std::array<uint8_t, sizeof(uint64_t)>>(aData);
        std::ranges::copy(std::span(cWhole).first(bytes.size()), bytes.begin());

        m_bitPosition += aCount;
        return true;
    }

    std::optional<std::span<uint8_t>> Buffer::Writer::Place(size_t aCount)
    {
        m_bitPosition = NextWholeByte(m_bitPosition);
        if (!Reserve(aCount))
            return std::nullopt;
        const auto cBytes = Bytes().subspan(GetBytePosition(), aCount);
        m_bitPosition += aCount * 8;
        return cBytes;
    }
}
