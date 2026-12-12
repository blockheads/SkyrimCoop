#include <array>
#include <tools/rules/Difficulty.h>
#include <tools/rules/Text.h>

namespace Coop
{
namespace
{
constexpr std::array<std::string_view, 6> kNames{"Novice", "Apprentice", "Adept", "Expert", "Master", "Legendary"};
} // namespace

std::string_view DifficultyName(uint32_t aValue) noexcept
{
    return aValue < kNames.size() ? kNames[aValue] : std::string_view{};
}

std::optional<uint32_t> DifficultyNumber(std::string_view aName) noexcept
{
    if (aName.size() == 1 && aName.front() >= '0' && aName.front() <= '5')
        return static_cast<uint32_t>(aName.front() - '0');
    for (uint32_t i = 0; i < kNames.size(); ++i)
        if (SameChatWord(aName, kNames.at(i)))
            return i;
    return {};
}

DifficultyStep DecideDifficulty(PlayerId aHost, PlayerId aSender, uint32_t aChoice,
                                std::optional<uint32_t> aShared) noexcept
{
    if (aSender == PlayerId{} || DifficultyName(aChoice).empty())
        return DifficultyStep::Ignore;
    if (aSender != aHost)
        return DifficultyStep::Refuse;
    return aShared == aChoice ? DifficultyStep::Ignore : DifficultyStep::Publish;
}

DifficultyChange FollowDifficulty(uint32_t aNative, std::optional<uint32_t> aShared,
                                  std::optional<uint32_t> aPrevious) noexcept
{
    if ((aShared && DifficultyName(*aShared).empty()) || DifficultyName(aNative).empty())
        return {aPrevious, {}};
    const auto target = aShared ? aShared : aPrevious;
    if (!target || DifficultyName(*target).empty())
        return {};
    DifficultyChange change;
    if (aShared)
        change.previous = aPrevious.value_or(aNative);
    if (aNative != *target)
        change.apply = *target;
    return change;
}
} // namespace Coop
