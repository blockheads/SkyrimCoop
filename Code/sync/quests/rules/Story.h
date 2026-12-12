#pragma once
#include <Values/Quests.h>
#include <array>
#include <map>
#include <optional>
#include <party/ActivityTypes.h>
#include <span>

namespace Coop
{
// Values of BGSStoryEventMember::type.
enum class StoryField : uint8_t
{
    Handle,
    Form,
    Location,
    Integer,
    Keyword
};

enum class StorySource : uint8_t
{
    Ordinary,
    Arrival,
    Kill,
    QuestStart
};

struct StorySchema
{
    uint32_t type{};
    StorySource source{};
    std::vector<StoryField> fields;
};

struct ObservedStory
{
    StorySchema schema;
    std::array<uint32_t, 6> values{}; // handles, stable form numbers and integers
};

struct StoryReference
{
    uint32_t form{};
    bool actor{};
};

[[nodiscard]] bool OwnsDeed(PlayerId aSender, const ActorFacts& aPlayer, const StoryDeed& aDeed);
[[nodiscard]] bool FitsStory(const StorySchema& aSchema, const StoryDeed& aDeed);
[[nodiscard]] std::optional<StoryDeed> DescribeStory(const ObservedStory& aEvent, ActorLife aLocal,
                                                   const std::array<StoryReference, 6>& aReferences);
using StoryBuffer = std::array<uint64_t, 6>;
[[nodiscard]] std::optional<StoryBuffer> PackStory(std::span<const StoryField> aFields,
                                                  std::span<const uint64_t> aValues);

struct PartyLocations
{
    std::map<PlayerId, uint32_t> occupied;
    [[nodiscard]] bool Enter(PlayerId aPlayer, uint32_t aLocation);
};
} // namespace Coop
