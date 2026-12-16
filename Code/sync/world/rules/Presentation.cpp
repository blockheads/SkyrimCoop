#include <utility>
#include <world/rules/Presentation.h>
#include <world/rules/State.h>

namespace Coop
{

RestScan ScanRest(ActionId aCompleted, uint64_t aNow)
{
    // A reset can remove the only bit that would identify an edit after fast-forward.
    if (aCompleted == ActionId{})
        return {true, {}};
    return {false, aNow + 15000};
}

uint32_t RestObservation(uint32_t aPrevious, const ObjectFacts& aHere)
{
    return aPrevious | aHere.recorded | AccessFields(aHere.kind);
}

ObjectUse RestRequestFor(ActorLife aPlayer, ObjectId aId, ActionId aCompleted, uint32_t aFields)
{
    ObjectUse refresh{aPlayer, aId, ObjectVerb::Refresh, aCompleted};
    refresh.observed = aFields;
    return refresh;
}

bool RestTimedOut(ActionId aCompleted, uint64_t aUntil, uint64_t aNow)
{
    return aCompleted != ActionId{} && aNow >= aUntil;
}

VerifyStep BeginVerification(bool aPending, const uint32_t* apWaiting)
{
    if (aPending)
        return VerifyStep::Wait;
    if (!apWaiting)
        return VerifyStep::Finish;
    return *apWaiting ? VerifyStep::Wait : VerifyStep::Read;
}

RestVerification VerifyPlacement(const RestRecord& aCheck, const ObjectReport& aLatest,
                                 const std::optional<ObjectFacts>& aHere)
{
    if (!aHere || aHere->address != aCheck.address)
        return {true};
    const auto fields = RestFields(*aHere, aLatest) & aCheck.fields;
    if (!fields)
        return {};
    return {true, ((aHere->recorded ^ aCheck.recorded) & fields) ? fields : 0u};
}

ObjectScan AttachmentScan(bool aInitial)
{
    return aInitial ? ObjectScan::PosesAndAccess : ObjectScan::ChangesAndAccess;
}

WakePlan WakeObject(ObjectId aId, ActorLife aPlayer, const ObjectReport* apKnown, uint32_t aWaiting, bool aAnimated,
                    const std::optional<ObjectFacts>& aHere)
{
    const auto access = aHere ? AccessFields(aHere->kind) : 0u;
    // A rebuilt model needs a pose, never an old activation.
    if (apKnown)
        aWaiting |= apKnown->fields & ~(ObjectGraph | access);
    if (!aHere || (!access && !aAnimated && (!aHere->recorded || (apKnown && !(aHere->recorded & ~apKnown->fields)))))
        return {aWaiting};
    ObjectUse refresh{aPlayer, aId, ObjectVerb::Refresh};
    refresh.observed = aHere->recorded | access;
    return {aWaiting, refresh};
}

ReplicaStart BeginReplica(const ObjectReport& aWanted, bool aAddress, bool aSnap, bool aCreated)
{
    if (!(aWanted.fields & ObjectCreate) || aAddress || aWanted.state.flags.deleted)
        return ReplicaStart::Inspect;
    return aSnap && !aCreated ? ReplicaStart::Adopt : ReplicaStart::Create;
}

std::optional<ObjectAddress> AdoptReplica(const ObjectReport& aWanted, const std::optional<ObjectFacts>& aSaved,
                                          bool aMadeHere)
{
    // Even matching poses and numbers can belong to a different allocation.
    if (aSaved && !aMadeHere && SameSavedObject(*aSaved, aWanted))
        return aSaved->address;
    return {};
}

ReplicaPlan PresentObject(const ObjectReport& aWanted, uint32_t aWaiting, uint32_t aFields, bool aSnap, bool aAnimated,
                          const std::optional<ObjectFacts>& aHere, const RestRecord* apCheck)
{
    if (!aHere)
        return {.waiting = aWaiting | aFields};
    const auto plan = PlanObject(*aHere, aWanted, aFields, aSnap);
    const auto waiting = (aWaiting & ~aFields) | plan.wait;
    const auto access = AccessFields(aHere->kind);
    // Access is refreshed at attachment. Avoid a permanent row for every shop and passage.
    const bool forget = aSnap && aWanted.id.birth == ActionId{} && access &&
                        !(aWanted.fields & ~(access | ObjectFlags)) && !waiting && !aAnimated;
    return {plan.apply, waiting, (aFields & ObjectOpen) && !aWanted.state.open, apCheck && !apCheck->address.form,
            forget};
}

std::optional<uint32_t> PendingBeforeEdit(uint32_t aWaiting, const ObjectReport* apNext)
{
    // A repair received with the new model cancels the deferred cut before it can drop debris.
    if (!aWaiting || !apNext)
        return {};
    return aWaiting & ~apNext->fields;
}

ReplicaUpdate MergeReplica(ObjectReport aLatest, bool aAnimated, const ObjectReport& aEdit)
{
    MergeObject(aLatest, aEdit);
    return {std::move(aLatest), aAnimated || (aEdit.fields & ObjectGraph),
            aEdit.state.flags.deleted && aEdit.id.birth != ActionId{}};
}

ClipReplay ReplayClip(uint64_t aSince, uint64_t aNow, const std::optional<ObjectFacts>& aHere,
                      std::optional<bool> aPlayed)
{
    // PlayAnimation can reject the return swing until this game's forward clip has ended.
    if (!aHere || !KeepClip(aSince, aNow, aHere->model))
        return ClipReplay::Discard;
    if (!aPlayed)
        return ClipReplay::Play;
    return *aPlayed ? ClipReplay::Discard : ClipReplay::Retry;
}

bool DiscardReplica(const ObjectReport& aLatest, bool aAnimated)
{
    return aLatest.id == ObjectId{} && !aAnimated;
}

ObjectReceipt ReceiveObject(const ObjectReport& aState, ActionId aCompleted, bool aAttached, bool aHost)
{
    ObjectReceipt receipt;
    if (!ValidReport(aState))
        return {};
    if (aState.rest != ActionId{})
    {
        if (!aState.snap || aState.rest != aCompleted || !aAttached)
            return {};
        receipt.consume = true;
        if (aState.id.birth == ActionId{} && (aState.fields & kRestRows))
            receipt.verify = RestRecord{{}, aState.fields, aState.recorded};
    }
    else
        receipt.cancel = true;
    receipt.accept = true;
    receipt.rememberUse = aState.used != ActionId{};
    receipt.queue = !aHost;
    receipt.clearPrediction = !aHost && (aState.snap || aState.state.flags.deleted);
    return receipt;
}

std::optional<ObjectId> TrackedPlacement(BodyId aId)
{
    if (aId.life != LifeId{} || aId.subject >= SubjectId{0xff000000})
        return {};
    return ObjectId{static_cast<uint32_t>(aId.subject)};
}

uint32_t TrackedFields(uint32_t aFields)
{
    // A model can become dynamic after an ordinary move was queued for it.
    return aFields & ~ObjectMove;
}

ClipReceipt ReceiveClip(const ObjectClip& aClip, PlayerId aLocal, bool aPredicted)
{
    // Another player pulling the same lever also consumes a prediction. Script clips have no player.
    const bool predicted = aClip.playedBy != PlayerId{} && aPredicted;
    return {predicted, !predicted && aClip.playedBy != aLocal};
}
} // namespace Coop
