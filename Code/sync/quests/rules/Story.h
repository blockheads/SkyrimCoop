#pragma once
#include <quests/QuestTypes.h>
#include <array>
#include <copy/CopyTypes.h>
#include <map>
#include <optional>
#include <party/ActivityTypes.h>
#include <scripts/ScriptTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] bool OwnsDeed(PlayerId aSender, const ActorFacts& aPlayer, const StoryDeed& aDeed);
enum class DeedStep : uint8_t
{
    Discard,
    Wait,
    Raise
};
[[nodiscard]] DeedStep DecideDeed(const StoryDeed& aDeed, const ScriptMember* apMember,
                                  const Representation* apActor, uint64_t aElapsedMs);
[[nodiscard]] bool FitsStory(const StorySchema& aSchema, const StoryDeed& aDeed);
[[nodiscard]] std::optional<StoryDeed> DescribeStory(const ObservedStory& aEvent, ActorLife aLocal,
                                                   const std::array<StoryReference, 6>& aReferences);
[[nodiscard]] std::optional<StoryBuffer> PackStory(std::span<const StoryField> aFields,
                                                  std::span<const uint64_t> aValues);

struct StoryTicket
{
    PlayerId player{};
    ActorLife body{};
    uint32_t handle{};
    bool visited{};
};

struct StoryChoice
{
    bool process{};
    std::optional<ScriptCause> cause;
};

[[nodiscard]] StoryChoice DecideVisit(const ScriptView& aView, StoryVisit aVisit, uint32_t aLocalHandle,
                                      const StoryTicket* apTicket);

struct PartyLocations
{
    std::map<PlayerId, uint32_t> occupied;
    [[nodiscard]] bool Enter(PlayerId aPlayer, uint32_t aLocation);
};

struct VisitUpdate
{
    StoryChoice choice;
    std::optional<PartyLocations> locations;
    std::optional<StoryTicket> remember;
};
[[nodiscard]] VisitUpdate BeginVisit(bool aHost, const ScriptView* apView, StoryVisit aVisit, uint32_t aLocal,
                                      const StoryTicket* apTicket, const PartyLocations& aLocations);
[[nodiscard]] bool QueueGuestStory(bool aHost, bool aReplaying);
[[nodiscard]] std::optional<ActorLife> DeedAuthor(std::span<const ScriptMember> aParty);
[[nodiscard]] bool SubmitDeed(ActorLife aLocal, ActorLife aPlayer, const ObservedStory& aEvent);
[[nodiscard]] bool AcceptDeed(PlayerId aHost, PlayerId aSender, const ActorFacts& aPlayer, const StoryDeed& aDeed);
[[nodiscard]] DeedStep RaiseStory(const StoryDeed& aDeed, const std::optional<StorySchema>& aSchema);

} // namespace Coop
