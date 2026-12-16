#pragma once
#include <Values/BodyMotion.h>
#include <world/ObjectTypes.h>

namespace Coop
{

struct RestScan
{
    bool reset{};
    std::optional<uint64_t> until;
};
enum class VerifyStep : uint8_t
{
    Wait,
    Read,
    Finish
};
struct RestVerification
{
    bool finish{};
    uint32_t record{};
};
struct WakePlan
{
    uint32_t waiting{};
    std::optional<ObjectUse> request;
};
enum class ReplicaStart : uint8_t
{
    Inspect,
    Adopt,
    Create
};
struct ReplicaPlan
{
    NativeEdit apply;
    uint32_t waiting{};
    bool close{}, verify{}, forget{};
};
struct ReplicaUpdate
{
    ObjectReport latest;
    bool animated{}, retire{};
};
enum class ClipReplay : uint8_t
{
    Discard,
    Play,
    Retry
};
struct ObjectReceipt
{
    bool accept{}, consume{}, cancel{}, rememberUse{}, queue{}, clearPrediction{};
    std::optional<RestRecord> verify;
};
struct ClipReceipt
{
    bool consume{}, queue{};
};

[[nodiscard]] RestScan ScanRest(ActionId aCompleted, uint64_t aNow);
[[nodiscard]] uint32_t RestObservation(uint32_t aPrevious, const ObjectFacts& aHere);
[[nodiscard]] ObjectUse RestRequestFor(ActorLife aPlayer, ObjectId aId, ActionId aCompleted, uint32_t aFields);
[[nodiscard]] bool RestTimedOut(ActionId aCompleted, uint64_t aUntil, uint64_t aNow);
[[nodiscard]] VerifyStep BeginVerification(bool aPending, const uint32_t* apWaiting);
[[nodiscard]] RestVerification VerifyPlacement(const RestRecord& aCheck, const ObjectReport& aLatest,
                                               const std::optional<ObjectFacts>& aHere);
[[nodiscard]] ObjectScan AttachmentScan(bool aInitial);
[[nodiscard]] WakePlan WakeObject(ObjectId aId, ActorLife aPlayer, const ObjectReport* apKnown, uint32_t aWaiting,
                                  bool aAnimated, const std::optional<ObjectFacts>& aHere);
[[nodiscard]] ReplicaStart BeginReplica(const ObjectReport& aWanted, bool aAddress, bool aSnap, bool aCreated);
[[nodiscard]] std::optional<ObjectAddress> AdoptReplica(const ObjectReport& aWanted,
                                                        const std::optional<ObjectFacts>& aSaved, bool aMadeHere);
[[nodiscard]] ReplicaPlan PresentObject(const ObjectReport& aWanted, uint32_t aWaiting, uint32_t aFields, bool aSnap,
                                        bool aAnimated, const std::optional<ObjectFacts>& aHere,
                                        const RestRecord* apCheck);
[[nodiscard]] std::optional<uint32_t> PendingBeforeEdit(uint32_t aWaiting, const ObjectReport* apNext);
[[nodiscard]] ReplicaUpdate MergeReplica(ObjectReport aLatest, bool aAnimated, const ObjectReport& aEdit);
[[nodiscard]] ClipReplay ReplayClip(uint64_t aSince, uint64_t aNow, const std::optional<ObjectFacts>& aHere,
                                    std::optional<bool> aPlayed);
[[nodiscard]] bool DiscardReplica(const ObjectReport& aLatest, bool aAnimated);
[[nodiscard]] ObjectReceipt ReceiveObject(const ObjectReport& aState, ActionId aCompleted, bool aAttached, bool aHost);
[[nodiscard]] std::optional<ObjectId> TrackedPlacement(BodyId aId);
[[nodiscard]] uint32_t TrackedFields(uint32_t aFields);
[[nodiscard]] ClipReceipt ReceiveClip(const ObjectClip& aClip, PlayerId aLocal, bool aPredicted);
} // namespace Coop
