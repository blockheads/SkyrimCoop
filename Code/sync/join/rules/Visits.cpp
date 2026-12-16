#include <algorithm>
#include <join/rules/Visits.h>

namespace Coop
{
VisitReply ReviewReply(const EntryStatus& aStatus, VisitPath aPath, size_t aOffset, size_t aSize, bool aBase,
                       const EntryStatus& aReply)
{
    const auto step = DecideReply(aStatus, aPath == VisitPath::AwaitingWorld, aOffset, aSize, aReply);
    if (step == ReplyStep::BeginTransfer && aStatus.phase != EntryPhase::Waiting)
        return {step, aStatus.phase};
    if (step == ReplyStep::RetryFull && !aBase)
        return {ReplyStep::Ignore};
    return {step};
}

std::optional<Character> PreviewVisitor(const Character& aChoice, CharacterPresence aPresence, const Character* apSaved,
                                        StoryId aStory, std::span<const Gift> aHistory)
{
    if (aPresence.Reserved())
        return {};
    return ResolveCharacter(aChoice, apSaved, aStory, aHistory, CharacterSource::Joining);
}

bool KeepFollower(VisitPath aPath, EntryPhase aPhase, bool aWaiting)
{
    return !aWaiting && aPath != VisitPath::Joining &&
           (aPhase == EntryPhase::Waiting || aPhase == EntryPhase::Transfer);
}

Reservation ReserveActor(SubjectId aActor, bool aWait, bool aCapture, std::span<const ReservedActor> aReserved)
{
    if (aCapture && !aWait)
        return Reservation::Reject;
    for (const auto& seat : aReserved)
        if (seat.actor == aActor && (aWait || !seat.waiting))
            return Reservation::Reject;
    return aWait ? Reservation::Wait : Reservation::Enter;
}

VisitExit RefuseVisit(VisitPath aPath, std::optional<EntryPhase> aRefusal)
{
    return {aRefusal && aPath == VisitPath::AwaitingWorld && *aRefusal != EntryPhase::TimedOut,
            aPath == VisitPath::Joining};
}

VisitTransfer NextTransfer(VisitPath aPath, bool aWorld, uint64_t aSince, uint64_t aNow, size_t aOffset, size_t aSize,
                           std::optional<bool> aStarted)
{
    if (Expired(aSince, aNow))
        return VisitTransfer::Timeout;
    if (aPath == VisitPath::AwaitingWorld || !aWorld)
        return VisitTransfer::Wait;
    if (aStarted == false)
        return VisitTransfer::Failed;
    if (!aSize && !aStarted)
        return VisitTransfer::Start;
    return aOffset == aSize ? VisitTransfer::Wait : VisitTransfer::Send;
}

FileResult CheckPickup(SaveKey aKey, const std::string& aRecords, const FilePickup& aResult)
{
    if (aRecords.empty() || aResult.key != aKey)
        return FileResult::Wait;
    if (!aResult.files)
        return FileResult::Abort;
    return MatchesPickup(aKey, aResult, aRecords) ? FileResult::Stage : FileResult::Wait;
}

std::optional<EntryPhase> CaptureExpiry(std::optional<uint64_t> aSince, uint64_t aNow)
{
    if (aSince && Expired(*aSince, aNow))
        return EntryPhase::TimedOut;
    return {};
}

std::optional<EntryPhase> StageCapture(bool aImage, bool aCapture)
{
    if (!aImage || !aCapture)
        return EntryPhase::Failed;
    return {};
}

HeldOffer AcceptOffer(bool aPlaying, std::optional<EntryPhase> aVisitor, std::span<const std::string> aSaves)
{
    if (std::ranges::any_of(aSaves, [](const auto& id) { return id.size() != 32; }))
        return HeldOffer::Ignore;
    if (aPlaying)
        return HeldOffer::Playing;
    return aVisitor == EntryPhase::Waiting ? HeldOffer::Visitor : HeldOffer::Ignore;
}

void SaveAudience::Consider(PlayerId aPlayer, PlayerId aHost, const std::vector<std::string>* apHeld)
{
    // The next upload can serve newcomers who have yet to offer a base.
    if (aPlayer == aHost || !apHeld)
        return;
    offered = true;
    std::erase_if(common, [&](const auto& id) { return std::ranges::find(*apHeld, id) == apHeld->end(); });
}

bool ShareWithGuests(size_t aPlaying)
{
    return aPlaying > 1;
}

UploadPlan PlanUpload(const std::string* apImage, bool aUploading, bool aData, std::string_view aDigest)
{
    if (!apImage)
        return {};
    return {true, aUploading, aData && aDigest == *apImage};
}

bool NeedsUpload(PlayerId aPlayer, PlayerId aHost, const std::vector<std::string>* apHeld, std::string_view aBase,
                 std::string_view aSave)
{
    if (aPlayer == aHost)
        return false;
    if (!aBase.empty() && (!apHeld || std::ranges::find(*apHeld, aBase) == apHeld->end()))
        return false;
    return !apHeld || std::ranges::find(*apHeld, aSave) == apHeld->end();
}

UploadTick ScheduleUpload(uint64_t aNow, uint64_t aNext, size_t aRecipients)
{
    if (!aRecipients || aNow < aNext)
        return {aNext, 0};
    // One background piece per interval. A busy player yields its turn.
    return {aNow + 125, aRecipients, 1};
}

UploadTurn DecideUploadTurn(bool aPlaying, bool aAvailable)
{
    if (!aPlaying)
        return UploadTurn::Skip;
    return aAvailable ? UploadTurn::Send : UploadTurn::Defer;
}
} // namespace Coop
