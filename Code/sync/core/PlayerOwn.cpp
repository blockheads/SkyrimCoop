#include <core/PlayerOwn.h>

#include <algorithm>
#include <array>
#include <bit>

namespace
{
constexpr uint64_t kMaxCount = 4096;
constexpr uint16_t kMaxName = 1023; // ReadBSFixedString's stack buffer is 1024 bytes (36002)

struct Bytes
{
    std::string_view Data;
    size_t At = 0;

    bool Take(size_t aCount) noexcept
    {
        if (aCount > Data.size() - At)
            return false;
        At += aCount;
        return true;
    }
    template <class T> bool Read(T& aValue) noexcept
    {
        if (sizeof(T) > Data.size() - At)
            return false;
        std::array<char, sizeof(T)> bytes{};
        std::ranges::copy(Data.substr(At, sizeof(T)), bytes.begin());
        aValue = std::bit_cast<T>(bytes);
        At += sizeof(T);
        return true;
    }
    // The engine's variable-size count (BGSLoadFormBuffer 36004): its low 2 bits say 1, 2 or 4 bytes.
    bool Count(uint64_t& aCount) noexcept
    {
        if (At >= Data.size())
            return false;
        const uint8_t cKind = static_cast<uint8_t>(Data[At]) & 3;
        uint32_t raw = 0;
        if (cKind == 0)
        {
            uint8_t value = 0;
            if (!Read(value))
                return false;
            raw = value;
        }
        else if (cKind == 1)
        {
            uint16_t value = 0;
            if (!Read(value))
                return false;
            raw = value;
        }
        else if (cKind != 2 || !Read(raw))
            return false;
        aCount = raw >> 2;
        return aCount <= kMaxCount;
    }
    // A form id as our save hook writes it (SaveLoad.cpp): two varints.
    bool FormId() noexcept
    {
        for (int i = 0; i < 2; ++i)
        {
            uint8_t byte = 0;
            do
                if (!Read(byte))
                    return false;
            while (byte & 0x80);
        }
        return true;
    }
};
} // namespace

namespace PlayerOwn
{
bool GlobalReadable(uint32_t aType, std::string_view acData) noexcept
{
    Bytes bytes{acData};
    switch (aType)
    {
    case PlayerOwnState::kMagicFavorites: // spells, then hotkeys: a count and form ids each (52013)
        for (int list = 0; list < 2; ++list)
        {
            uint64_t count = 0;
            if (!bytes.Count(count))
                return false;
            for (uint64_t i = 0; i < count; ++i)
                if (!bytes.FormId())
                    return false;
        }
        return bytes.At == acData.size();
    case PlayerOwnState::kMiscStats: // u32 count; per stat a u16-length name, a category byte, a u32 value (36835)
    {
        uint32_t count = 0;
        if (!bytes.Read(count) || count > kMaxCount)
            return false;
        for (uint32_t i = 0; i < count; ++i)
        {
            uint16_t length = 0;
            if (!bytes.Read(length) || length > kMaxName || !bytes.Take(length + 1u + 4u))
                return false;
        }
        return bytes.At == acData.size();
    }
    case PlayerOwnState::kPlayerControls: // three handler bytes, data+0x28's two, one more (42363, this build's save version)
        return acData.size() == 6;
    default:
        return false;
    }
}

void Age(PlayerOwnState& aState, float aSeconds) noexcept
{
    for (PlayerOwnState::Effect& effect : aState.Effects)
        effect.Elapsed += aSeconds;
    std::erase_if(aState.Effects, [](const PlayerOwnState::Effect& acEffect) { return acEffect.Elapsed >= acEffect.Duration; });
    for (PlayerOwnState::Cooldown& cooldown : aState.Cooldowns)
        cooldown.Seconds -= aSeconds;
    std::erase_if(aState.Cooldowns, [](const PlayerOwnState::Cooldown& acCooldown) { return acCooldown.Seconds <= 0.f; });
}
} // namespace PlayerOwn
