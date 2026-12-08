#include <scripts/StoryEventRules.h>

#include <algorithm>
#include <array>
#include <bit>
#include <span>

namespace StoryEventRules
{
namespace
{
bool IsNarrow(MemberType aType) noexcept
{
    return aType == MemberType::kReference || aType == MemberType::kInteger;
}
} // namespace

std::optional<std::vector<StoryEvent::Member>> ToSend(std::span<const MemberType> aTypes, std::span<const uint64_t> aMembers,
                                                      const std::function<Named(uint32_t aHandle)>& acReference,
                                                      const std::function<std::optional<GameId>(uint64_t aForm)>& acForm) noexcept
{
    using Member = StoryEvent::Member;
    std::vector<Member> members;
    for (size_t i = 0; i < aTypes.size() && i < aMembers.size() && i < StoryEvent::kMaxMembers; ++i)
    {
        Member& member = members.emplace_back();
        switch (aTypes[i])
        {
        case MemberType::kReference:
        {
            const Named cNamed = acReference(static_cast<uint32_t>(aMembers[i]));
            if (cNamed.Is == Named::kActor)
                return std::nullopt;
            if (cNamed.Is == Named::kThisPlayer)
                member.Type = Member::kCharacter;
            else if (cNamed.Is == Named::kObject)
                member = {Member::kReference, cNamed.Id};
            break;
        }
        case MemberType::kInteger: member = {.Type = Member::kInteger, .Value = static_cast<uint32_t>(aMembers[i])}; break;
        default:
            if (const auto cId = aMembers[i] ? acForm(aMembers[i]) : std::nullopt)
                member = {Member::kForm, *cId};
            break;
        }
    }
    return members;
}

std::optional<Raw> Layout(std::span<const MemberType> aTypes, std::span<const uint64_t> aValues) noexcept
{
    if (aValues.size() > aTypes.size() || aTypes.size() > StoryEvent::kMaxMembers)
        return std::nullopt;
    // At most kMaxMembers members of 8 bytes at most: within Raw.
    std::array<uint8_t, sizeof(Raw)> bytes{};
    const auto cPut = [&bytes](size_t aOffset, auto aValue) {
        std::ranges::copy(std::bit_cast<std::array<uint8_t, sizeof(aValue)>>(aValue), std::span(bytes).subspan(aOffset).begin());
    };
    size_t offset = 0;
    for (size_t i = 0; i < aTypes.size(); ++i)
    {
        const uint64_t cValue = i < aValues.size() ? aValues[i] : 0;
        if (IsNarrow(aTypes[i]))
        {
            const auto cNarrow = static_cast<uint32_t>(cValue);
            cPut(offset, cNarrow);
            offset += sizeof(cNarrow);
        }
        else
        {
            offset = (offset + 7) & ~size_t{7};
            cPut(offset, cValue);
            offset += sizeof(cValue);
        }
    }
    return std::bit_cast<Raw>(bytes);
}

bool Fits(MemberType aType, StoryEvent::Member::Kind aKind) noexcept
{
    using Member = StoryEvent::Member;
    if (aKind == Member::kNone)
        return true;
    switch (aType)
    {
    case MemberType::kReference: return aKind == Member::kCharacter || aKind == Member::kReference;
    case MemberType::kInteger: return aKind == Member::kInteger;
    default: return aKind == Member::kForm;
    }
}

std::string TypeName(uint32_t aType) noexcept
{
    const auto cName = std::bit_cast<std::array<char, 4>>(aType);
    return {cName.begin(), cName.end()};
}
} // namespace StoryEventRules
