#include <Wire/Serialization.h>

#include <array>
#include <bit>

namespace Wire
{
    std::string Serialization::ReadString(Buffer::Reader& aReader)
    {
        std::string result;

        const uint16_t len = static_cast<uint16_t>(ReadCount(aReader, 0xFFFF));
        result.resize(len);
        aReader.ReadBytes(std::span(result));

        return result;
    }

    void Serialization::WriteString(Buffer::Writer& aWriter, const std::string& acString)
    {
        const uint16_t len = acString.size() & 0xFFFF;

        WriteVarInt(aWriter, len);
        aWriter.WriteBytes(std::span<const char>(acString).first(len));
    }

    uint64_t Serialization::ReadVarInt(Buffer::Reader& aReader)
    {
        uint64_t value = 0;
        return TryReadVarInt(aReader, value) ? value : 0;
    }

    bool Serialization::TryReadVarInt(Buffer::Reader& aReader, uint64_t& aValue) noexcept
    {
        aValue = 0;
        for (uint32_t shift = 0; shift < 64; shift += 7)
        {
            uint64_t bits = 0, more = 0;
            if (!aReader.ReadBits(bits, 7) || !aReader.ReadBits(more, 1))
                return false;
            if (shift == 63 && bits > 1)
                break;
            aValue |= bits << shift;
            if (!more)
                return true;
        }
        aReader.Fail(); // more than 64 bits
        return false;
    }

    uint64_t Serialization::ReadCount(Buffer::Reader& aReader, uint64_t aMax) noexcept
    {
        // Every element takes at least one bit.
        const uint64_t cCount = ReadVarInt(aReader);
        if (cCount <= aMax && cCount <= aReader.BitsLeft())
            return cCount;
        aReader.Fail();
        return 0;
    }

    void Serialization::WriteVarInt(Buffer::Writer& aWriter, uint64_t aValue)
    {
        do
        {
            aWriter.WriteBits(aValue, 7);

            aValue >>= 7;

            WriteBool(aWriter, aValue != 0);
        } while (aValue > 0);
    }

    bool Serialization::ReadBool(Buffer::Reader& aReader)
    {
        uint64_t value = 0;
        aReader.ReadBits(value, 1);

        return value == 1;
    }

    void Serialization::WriteBool(Buffer::Writer& aWriter, bool aValue)
    {
        const uint64_t value = aValue ? 1 : 0;
        aWriter.WriteBits(value, 1);
    }

    float Serialization::ReadFloat(Buffer::Reader& aReader)
    {
        std::array<uint8_t, sizeof(float)> bytes{};
        aReader.ReadBytes(std::span(bytes));
        return std::bit_cast<float>(bytes);
    }

    void Serialization::WriteFloat(Buffer::Writer& aWriter, float aValue)
    {
        const auto cBytes = std::bit_cast<std::array<uint8_t, sizeof(aValue)>>(aValue);
        aWriter.WriteBytes(std::span(cBytes));
    }
}
