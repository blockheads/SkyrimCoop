#pragma once
#include <followers/FollowerTypes.h>
#include <party/ActivityTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] bool IsFollower(const Companion& aActor);
[[nodiscard]] const Leader* FollowWhom(std::span<const Leader> aParty, CharacterId aPreferred, PlayerId aHost,
                                       const Destination& aFrom);
[[nodiscard]] bool StoryFollow(const Companion& aActor, uint32_t aPackage);
[[nodiscard]] const Leader* SeekPlayer(std::span<const Leader> aParty, ActorLife aChosen, const Destination& aFrom);
[[nodiscard]] CharacterId FollowOrder(const FollowerEvent& aEvent, const Companion& aActor,
                                      std::span<const Leader> aParty);
[[nodiscard]] bool RequestActivation(const Companion& aActor);
[[nodiscard]] bool KeepsLocalPress(const Companion& aActor);
[[nodiscard]] bool AcceptPress(const FollowerRequest& aRequest, uint64_t aPrevious, ActorFacts aPlayer,
                               ActorFacts aTarget, PlayerId aHost);
[[nodiscard]] uint32_t ProvenFollow(const Companion& aActor, uint32_t aProvenPackage, uint32_t aSkyrimPlayer);
[[nodiscard]] bool RestartFollow(const Companion& aActor, uint32_t aProvenPackage, uint32_t aDesired);
[[nodiscard]] FollowStep NextFollow(const Companion& aActor, uint32_t aProvenPackage, uint32_t aDesired,
                                    bool aChanged, FollowRetry aRetry, uint64_t aNow);
[[nodiscard]] Destination CompanionSpot(Destination aArrival, uint32_t aSlot);
[[nodiscard]] bool BringAlong(const Companion& aActor, bool aHorse, const Destination& aArrival);
} // namespace Coop
