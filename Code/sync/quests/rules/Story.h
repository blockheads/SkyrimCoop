#pragma once
#include <quests/QuestTypes.h>
#include <array>
#include <map>
#include <optional>
#include <party/ActivityTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] bool OwnsDeed(PlayerId aSender, const ActorFacts& aPlayer, const StoryDeed& aDeed);
[[nodiscard]] bool FitsStory(const StorySchema& aSchema, const StoryDeed& aDeed);
[[nodiscard]] std::optional<StoryDeed> DescribeStory(const ObservedStory& aEvent, ActorLife aLocal,
                                                   const std::array<StoryReference, 6>& aReferences);
[[nodiscard]] std::optional<StoryBuffer> PackStory(std::span<const StoryField> aFields,
                                                  std::span<const uint64_t> aValues);

struct PartyLocations
{
    std::map<PlayerId, uint32_t> occupied;
    [[nodiscard]] bool Enter(PlayerId aPlayer, uint32_t aLocation);
};
} // namespace Coop
