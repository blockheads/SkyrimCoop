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

DifficultyChange FollowDifficulty(std::optional<uint32_t> aNative, std::optional<uint32_t> aShared,
                                  std::optional<uint32_t> aPrevious) noexcept
{
    const auto target = aShared ? aShared : aPrevious;
    if (!target || DifficultyName(*target).empty())
        return {aPrevious, {}};
    DifficultyChange change;
    if (aShared)
        change.previous = aPrevious ? aPrevious : aNative;
    if (aNative != target)
        change.apply = target;
    return change;
}

DifficultyUpdate SyncDifficulty(const DifficultyUpdate& aLast, WorldId aWorld, bool aHost,
                                std::optional<uint32_t> aShared, std::optional<uint32_t> aNative,
                                bool aChanged) noexcept
{
    DifficultyUpdate next{aWorld, aLast.value, {}, {}};
    next.refuse = !aHost && aChanged && aLast.world == aWorld && aLast.value.has_value();
    if (aShared && DifficultyName(*aShared).empty())
        aShared.reset();
    if (aWorld != aLast.world && (aShared || aLast.value))
    {
        // The replacement player needs both fields written even if the number is unchanged.
        next.value = aShared ? aShared : aLast.value;
        next.apply = next.value;
        // ResumeHost carries the accepted choice. Only a request still in the old inbox needs replay.
        if (aHost && !aShared)
            next.publish = aLast.publish;
        return next;
    }
    if (aHost && aNative && !DifficultyName(*aNative).empty() && aNative != aLast.value)
    {
        next.value = aNative;
        next.publish = aNative;
        return next;
    }
    // A local request is handled on one Game update and its notice on the next. A notice
    // in the first update can still describe the previous position of the menu slider.
    if (!aLast.publish && aShared && aShared != aLast.value)
    {
        next.value = aShared;
        next.apply = aShared;
    }
    return next;
}
} // namespace Coop
