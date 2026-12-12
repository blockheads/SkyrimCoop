#include <join/rules/CoSaveFiles.h>
#include <join/rules/SaveRequests.h>

namespace Coop
{
SaveAction DecideSaveRequest(SaveRequest aRequest, const SaveAccess& aAccess,
                             std::optional<uint64_t> aDeferredWorld) noexcept
{
    if (aDeferredWorld && (aRequest != SaveRequest::Console || aAccess.mode != SaveMode::Host ||
                           *aDeferredWorld != aAccess.world))
        return SaveAction::Cancel;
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

SaveRefusal ExplainRefusal(SaveRequest aRequest, SaveMode aMode, bool aToldAutosave) noexcept
{
    if (aMode == SaveMode::Solo)
        return {};
    if (aMode == SaveMode::Host)
        return {false, "The party isn't ready to save. Try again in a moment."};
    if (aRequest == SaveRequest::Load || aRequest == SaveRequest::QueuedLoad)
        return {aRequest == SaveRequest::Load,
                "Only the host loads saves: your game can't load while you're in a co-op session."};
    if (aToldAutosave && (aRequest == SaveRequest::Autosave || aRequest == SaveRequest::QueueAutosave))
        return {};
    return {false, "Only the host saves: your game can't save while you're in a co-op session."};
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
} // namespace Coop
