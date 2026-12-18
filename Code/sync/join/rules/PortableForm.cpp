#include <Values/CharacterSheet.h>
#include <bit>
#include <cmath>
#include <join/rules/PortableForm.h>

namespace Coop::PortableForm
{
namespace
{
constexpr uint32_t kMaxCount = 4096;
constexpr uint32_t kMaxName = 1023; // 36002 copies into a 1024-byte stack array, then terminates it.
constexpr uint8_t kTexture = 7, kClass = 10, kHeadPart = 12, kRace = 14, kColor = 133;
constexpr uint8_t kSpell = 22, kLeveledSpell = 82, kShout = 119;

struct Reader
{
    std::string_view left;

    bool Skip(size_t aSize)
    {
        if (aSize > left.size())
            return false;
        left.remove_prefix(aSize);
        return true;
    }

    std::optional<uint32_t> Number(unsigned aWidth)
    {
        if (aWidth > sizeof(uint32_t) || left.size() < aWidth)
            return {};
        uint32_t value{};
        for (unsigned i = 0; i < aWidth; ++i)
            value |= uint32_t{static_cast<unsigned char>(left[i])} << (i * 8);
        left.remove_prefix(aWidth);
        return value;
    }

    bool Name()
    {
        const auto length = Number(2);
        return length && *length <= kMaxName && Skip(*length);
    }

    bool FiniteFloat()
    {
        const auto bits = Number(4);
        return bits && std::isfinite(std::bit_cast<float>(*bits));
    }

    // 36004 uses the low two bits to select one, two or four bytes.
    std::optional<uint32_t> Count()
    {
        if (left.empty())
            return {};
        const auto kind = static_cast<unsigned char>(left.front()) & 3u;
        if (kind == 3)
            return {};
        const auto raw = Number(1u << kind);
        if (!raw || (*raw >> 2) > kMaxCount)
            return {};
        return *raw >> 2;
    }

    std::optional<uint32_t> Id()
    {
        const auto id = Number(4);
        if (!id || *id >= 0xff000000)
            return {};
        return id;
    }
};

struct Base : Reader
{
    References& forms;

    bool Reference(uint8_t aType, bool aNullable = false)
    {
        const auto id = Id();
        if (!id || (!*id && !aNullable))
            return false;
        forms.emplace_back(*id, aType);
        return true;
    }

    bool List(uint8_t aType, uint32_t aLimit = kMaxCount)
    {
        const auto count = Count();
        if (!count || *count > aLimit)
            return false;
        for (uint32_t i = 0; i < *count; ++i)
            if (!Reference(aType))
                return false;
        return true;
    }

    bool Face()
    {
        const auto head = Number(1);
        if (!head || *head > 1)
            return false;
        if (*head && (!Reference(kColor, true) || !Skip(4) || !Reference(kTexture, true)))
            return false;
        if (!List(kHeadPart, UINT8_MAX))
            return false;
        const auto morphs = Number(1);
        if (!morphs || *morphs > 1)
            return false;
        // TESNPC::FaceMorphs has fixed space for 19 sliders and four presets.
        if (!*morphs)
            return true;
        if (Number(4) != 19)
            return false;
        for (unsigned i = 0; i < 19; ++i)
            if (!FiniteFloat())
                return false;
        return Number(4) == 4 && Skip(16);
    }
};
} // namespace

std::optional<size_t> InspectBase(std::string_view aBytes, References& aForms)
{
    // 24387 and 24777, change form version 78. Factions, AI and outfits stay out of this record.
    References forms;
    Base base{{aBytes}, forms};
    if (!base.Skip(24) || !base.List(kSpell) || !base.List(kLeveledSpell) || !base.List(kShout) || !base.Name())
        return {};
    const auto skills = aBytes.size() - base.left.size();
    // The 52-byte skills section stores the NPC's +0x1BA value as a float at +0x2C.
    if (!base.Skip(44) || !base.FiniteFloat() || !base.Skip(4))
        return {};
    if (!base.Reference(kClass) || !base.Reference(kRace) || !base.Reference(kRace, true) || !base.Face())
        return {};
    const auto sex = base.Number(1);
    if (!sex || *sex > 1 || !base.left.empty())
        return {};
    aForms = std::move(forms);
    return skills;
}

bool InspectGlobal(uint32_t aType, std::string_view aBytes, std::vector<uint32_t>& aFavorites)
{
    if (aBytes.size() > kMaxPersonalGlobalBytes)
        return false;
    Reader bytes{aBytes};
    std::vector<uint32_t> favorites;
    switch (aType)
    {
    case kMiscStats: // MiscStatManager 36835
    {
        const auto count = bytes.Number(4);
        if (!count || *count > kMaxCount)
            return false;
        for (uint32_t i = 0; i < *count; ++i)
            if (!bytes.Name() || !bytes.Skip(5)) // category and value
                return false;
        break;
    }
    case kMagicFavorites: // MagicFavorites 52013, spells then hotkeys
        for (unsigned list = 0; list < 2; ++list)
        {
            const auto count = bytes.Count();
            if (!count)
                return false;
            for (uint32_t i = 0; i < *count; ++i)
            {
                const auto id = bytes.Id();
                if (!id || (!*id && list == 0))
                    return false;
                favorites.push_back(*id);
            }
        }
        break;
    case kPlayerControls: // PlayerControls 42363, version 78
        if (!bytes.Skip(6))
            return false;
        break;
    default:
        return false;
    }
    if (!bytes.left.empty())
        return false;
    aFavorites = std::move(favorites);
    return true;
}
} // namespace Coop::PortableForm
