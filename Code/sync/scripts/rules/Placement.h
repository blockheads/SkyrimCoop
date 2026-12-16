#pragma once
#include <copy/CopyTypes.h>
#include <scripts/WaitTypes.h>

namespace Coop
{
[[nodiscard]] const ScriptMember* PlacementOwner(const ScriptView& aView, PlayerId aSender, const ScriptPlace& aCall);
[[nodiscard]] bool TemporaryMarker(const ScriptPlacement& aWhat, const CreatedReference& aMade);
[[nodiscard]] bool PlacementExpired(uint64_t aNow, uint64_t aStart);
[[nodiscard]] std::optional<ActorLife> PlacedActor(ObjectAddress aMade, std::span<const ActorSource> aSources);
[[nodiscard]] std::optional<LocalPlacement> PlacedCopy(const CopyView& aView, const ScriptPlaced& aAnswer,
                                                       std::optional<ObjectAddress> aObject);

enum class PlaceEntry : uint8_t { Ignore, Resolve, Refuse, Queue };
enum class PlaceStep : uint8_t { Wait, Empty, Create, Identify, Reply };
struct ScriptPlacementPlan
{
    PlaceStep step{};
    std::optional<ActorKey> player;
    ScriptPlaced reply;
};
enum class ScriptCreationStep : uint8_t { Wait, Keep, Marker, Offer, Release };
struct ScriptCreationResult
{
    ScriptCreationStep step{};
    bool send{};
};
enum class LocalPlaceStep : uint8_t { Wait, Empty, Lookup, Read };
struct PlacementPost
{
    bool wait{}, send{};
};
[[nodiscard]] bool AdmitPlacement(WaitingStack aStack, PlacementAction aAction,
                                  const std::map<uint64_t, WaitingStack>& aWaiting);
[[nodiscard]] bool RememberMarker(const ScriptPlaced& aAnswer, ObjectAddress aLocal);
[[nodiscard]] bool TrimMarkers(size_t aCount);
[[nodiscard]] bool CanDisable(const ReturnedMarker& aMarker, WaitingStack aStack, uint32_t aForm);
[[nodiscard]] PlaceEntry ReceivePlacement(bool aPlaying, PlayerId aLocal, PlayerId aSender, const ScriptPlace& aRequest,
                                           uint64_t aLast, std::span<const HostPlacement> aCreations);
[[nodiscard]] std::optional<PlacementAction> ResolveCreation(PlayerId aSender, const ScriptPlace& aRequest,
                                                             const HostPlacement& aCreation);
[[nodiscard]] bool IssuedMarker(const ScriptPlace& aRequest, const ScriptPlaced& aIssued);
[[nodiscard]] ScriptPlacementPlan DecideScriptPlacement(const HostPlacement& aEntry, const ScriptView& aView,
    const CopyView& aActors, std::span<const ActorSource> aSources, bool aPort, uint64_t aNow);
[[nodiscard]] std::optional<ScriptPlaced> CreatedPlacement(const HostPlacement& aEntry);
[[nodiscard]] std::optional<ScriptPlaced> PlacedObject(const HostPlacement& aEntry, ObjectId aObject);
[[nodiscard]] ScriptCreationResult CompletePlacement(const HostPlacement& aEntry,
                                                     const std::optional<ScriptPlaced>& aReply);
[[nodiscard]] PlacementPost PostPlacement(const ScriptPlace& aCall, ActorLife aLocal);
[[nodiscard]] bool MatchPlacement(const GuestPlacement& aWait, const ScriptPlaced& aAnswer);
[[nodiscard]] LocalPlaceStep AwaitPlacement(const GuestPlacement& aWait, ActorLife aLocal, uint64_t aNow);
[[nodiscard]] PlacementAction PlacementAcknowledgement(bool aWaiting, bool aReturned);

} // namespace Coop
