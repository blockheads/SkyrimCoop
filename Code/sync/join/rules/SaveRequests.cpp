#include <join/rules/CoSaveFiles.h>
#include <join/rules/SaveRequests.h>

namespace Coop
{
SaveIdentity IdentityForSave(SaveIdentity aCurrent, bool aGameModded) noexcept
{
    // 442580 takes the flag from the filename. 35749 recomputes it only for a nonzero id.
    if (aCurrent.id)
        aCurrent.modded = aGameModded;
    return aCurrent;
}

bool CanRestoreIdentity(SaveIdentity aCurrent, SaveIdentity aBackup, bool aGameModded) noexcept
{
    // Only the private stem's zero id can give way to the recorded solo character.
    return aCurrent.id == 0 && IdentityForSave(aBackup, aGameModded) == aBackup;
}

SaveAction DecideSaveRequest(SaveRequest aRequest, const SaveAccess& aAccess, std::optional<uint64_t> aDeferredWorld,
                             ScratchUse aScratch) noexcept
{
    if (aRequest == SaveRequest::Load && aScratch == ScratchUse::Load)
        return SaveAction::Forward;
    if (aDeferredWorld &&
        (aRequest != SaveRequest::Console || aAccess.mode != SaveMode::Host || *aDeferredWorld != aAccess.world))
        return SaveAction::Cancel;
    if (aRequest == SaveRequest::Private)
        return aAccess.mode == SaveMode::Guest ? SaveAction::Cancel : SaveAction::Write;
    if (aAccess.mode == SaveMode::Solo)
        return SaveAction::Forward;
    if (aAccess.mode == SaveMode::Guest)
        return SaveAction::Refuse;

    if (aRequest == SaveRequest::Load || aRequest == SaveRequest::QueuedLoad ||
        aRequest == SaveRequest::QueueAutosave || aRequest == SaveRequest::QueueQuicksave)
        return SaveAction::Forward;
    if (aRequest == SaveRequest::Console && !aDeferredWorld)
        return SaveAction::Defer;
    if (!aAccess.records || aAccess.records->empty() || aAccess.records->size() > kMaxCoSaveRecordSize)
        return SaveAction::Refuse;
    return SaveAction::Write;
}

SaveFailure DeniedSave(SaveRequest aRequest, SaveMode aMode) noexcept
{
    if (aMode != SaveMode::Guest)
        return aMode == SaveMode::Host ? SaveFailure::NotReady : SaveFailure::None;
    const bool loading = aRequest == SaveRequest::Load || aRequest == SaveRequest::QueuedLoad;
    return loading ? SaveFailure::GuestLoad : SaveFailure::GuestSave;
}

SaveFailure DecideSaveResult(bool aSaved, bool aRecordRequired, std::optional<bool> aWritten,
                             bool aInterrupted) noexcept
{
    if (aWritten == false)
        return SaveFailure::RecordFailed;
    if (!aSaved)
        return SaveFailure::NativeFailed;
    // Solo saves can legitimately have no party record. Hosts and private transfers pin one.
    if (aRecordRequired && !aWritten.has_value())
        return SaveFailure::MissingRecord;
    return aInterrupted ? SaveFailure::Interrupted : SaveFailure::None;
}

bool MayCloseGift(std::optional<SaveRequest> aRequest) noexcept
{
    return aRequest == SaveRequest::Save || aRequest == SaveRequest::Console || aRequest == SaveRequest::Quicksave;
}

bool IsAutosave(SaveRequest aRequest) noexcept
{
    return aRequest == SaveRequest::Autosave || aRequest == SaveRequest::QueueAutosave;
}

SaveRefusal ExplainRefusal(SaveRequest aRequest, SaveFailure aReason, bool aToldAutosave, std::string_view aChooser)
{
    // A failed scratch pair is discarded. Only the join or backup can explain what the player should do.
    if (aRequest == SaveRequest::Private)
        return {};
    // An earlier quiet autosave refusal must not hide a file that Skyrim may already have written.
    if (aReason != SaveFailure::Interrupted && aToldAutosave && IsAutosave(aRequest))
        return {};
    switch (aReason)
    {
    case SaveFailure::GuestSave:
        return {false, "Only the host saves: your game can't save while you're in a co-op session."};
    case SaveFailure::GuestLoad:
        return {aRequest == SaveRequest::Load,
                "Only the host loads saves: your game can't load while you're in a co-op session."};
    case SaveFailure::NotReady:
        return {false, "The party isn't ready to save. Try again in a moment."};
    case SaveFailure::Question:
        if (aChooser.empty())
            return {false, "Wait for the message box to be answered before saving."};
        return {false, "Wait for " + std::string(aChooser) + " to answer the message box before saving."};
    case SaveFailure::CleaningUp:
        return {false, "Skyrim is still removing a co-op character. Close menus and resume play before saving again."};
    case SaveFailure::Busy:
        return {false, "Another save is in progress. Try again in a moment."};
    case SaveFailure::NativeFailed:
        return {false, "Skyrim couldn't write the save. Try again."};
    case SaveFailure::RecordFailed:
        return {false, "SkyrimCoop couldn't write the party record. Try saving again."};
    case SaveFailure::MissingRecord:
        return {false, "SkyrimCoop couldn't confirm the party record. Try saving again."};
    case SaveFailure::Interrupted:
        return {false, "The party changed during the save. Save again before leaving to keep your latest progress."};
    case SaveFailure::None:
    case SaveFailure::Count:
        return {};
    }
    return {};
}

GuestExit DecideGuestExit(GuestDeparture aCause, ExitFacts aFacts) noexcept
{
    // System > Quit can open the menu without a co-op leave request.
    if (aCause == GuestDeparture::None && (!aFacts.mainMenu || aFacts.loading))
        return {ExitStep::Playing, {}};

    std::string_view reason = "You left the session.";
    if (aCause == GuestDeparture::LostHost)
        reason = "The connection to the host was lost.";
    if (aCause == GuestDeparture::FailedArrival)
        reason = "Your game couldn't enter the host's world.";

    if (aFacts.loading)
        return {ExitStep::Wait, reason};
    if (aFacts.mainMenu)
        return {ExitStep::Finished, reason};

    constexpr uint64_t kFadeTimeoutMs = 5000;
    if (aFacts.attempts != 0 && aFacts.elapsedMs < kFadeTimeoutMs)
        return {ExitStep::Wait, reason};
    if (aFacts.attempts >= 2)
        return {ExitStep::Stalled, reason};
    return {ExitStep::ReturnToMenu, reason};
}

SavePlan PlanSave(SaveRequest aRequest, const SaveAccess& aAccess, std::optional<uint64_t> aDeferredWorld,
                  ScratchUse aScratch, bool aCleaning, bool aWriting, bool aNamed) noexcept
{
    if (aRequest == SaveRequest::Save && aScratch == ScratchUse::Capture)
        aRequest = SaveRequest::Private;
    const auto action = DecideSaveRequest(aRequest, aAccess, aDeferredWorld);
    if (action == SaveAction::Cancel)
        return {aRequest, action};
    if (aCleaning)
        return {aRequest, SaveAction::Refuse, SaveFailure::CleaningUp};
    if (aWriting)
        return {aRequest, SaveAction::Refuse, SaveFailure::Busy};
    if (action == SaveAction::Defer)
        return aNamed ? SavePlan{aRequest, action} : SavePlan{aRequest, SaveAction::Refuse, SaveFailure::NativeFailed};
    const bool host = aAccess.mode == SaveMode::Host;
    const auto source =
        aRequest == SaveRequest::Private ? RecordSource::Capture : (host ? RecordSource::Party : RecordSource::Solo);
    // A pending question on the host has a more specific refusal than missing records.
    return {aRequest, action, action == SaveAction::Refuse ? DeniedSave(aRequest, aAccess.mode) : SaveFailure::None,
            host, source};
}

bool ResetSaveNotice(const SaveAccess& aPrevious, const SaveAccess& aNext) noexcept
{
    return aPrevious.mode != aNext.mode || (aNext.mode != SaveMode::Guest && aPrevious.world != aNext.world);
}

bool WithdrawOnLoad(SaveMode aMode) noexcept
{
    return aMode == SaveMode::Host;
}

bool CanPublishSave(const SaveAccess* apBoundary, const std::string* apRecords) noexcept
{
    return apBoundary && apBoundary->mode == SaveMode::Host && apBoundary->world && !apBoundary->records && apRecords &&
           !apRecords->empty();
}

uint64_t DistributionHost(const SaveAccess& aAccess, LoadResult aLoad, bool aChanging, bool aTransfer,
                          WorldId aGame) noexcept
{
    if (aAccess.mode != SaveMode::Host || aLoad != LoadResult::Playing || aChanging || aTransfer ||
        aGame != WorldId{aAccess.world})
        return 0;
    return aAccess.world;
}

uint32_t PinnedVersion(uint32_t aVersion, bool aCurrent) noexcept
{
    return !aCurrent && aVersion == kWorldRecordVersion ? kInterruptedWorldVersion : aVersion;
}

bool CanInspectSave(const SaveAccess* apPinned, bool aCurrent, bool aActing) noexcept
{
    return apPinned && apPinned->mode == SaveMode::Host && apPinned->world && aCurrent && aActing;
}

SaveBlock DecideHostSave(std::optional<PlayerId> aChooser, std::optional<bool> aScriptsPending,
                         std::optional<SaveRequest> aRequest) noexcept
{
    if (aChooser)
        return {SaveFailure::Question, *aChooser};
    if (aScriptsPending != false)
        return {SaveFailure::NotReady, {}, aScriptsPending.has_value() && MayCloseGift(aRequest)};
    return {};
}
} // namespace Coop
