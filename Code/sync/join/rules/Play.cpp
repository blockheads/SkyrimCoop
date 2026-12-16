#include <join/rules/Play.h>

namespace Coop
{
JoinFailure CheckHosting(const PlayFrame& aFrame)
{
    if (aFrame.invalidRecords)
        return {JoinReason::HostFailed, "The save's party record could not be read."};
    if (!aFrame.ready || aFrame.mainMenu || !aFrame.idleStorage || aFrame.ordinary == LoadResult::Failed)
        return {JoinReason::HostFailed, "Wait for Skyrim to finish loading a game before hosting."};
    return {};
}

HostStep DecideHostLoad(const PlayFrame& aFrame, bool aHeld) noexcept
{
    using enum HostStep;
    if (aFrame.invalidRecords && (aFrame.ordinary == LoadResult::Failed || aFrame.ordinary == LoadResult::Loaded))
        return InvalidRecords;
    switch (aFrame.ordinary)
    {
    case LoadResult::Playing:
        if (aHeld)
            return aFrame.mainMenu ? LoadFailed : Hold;
        return aFrame.changingWorld ? Wait : Play;
    case LoadResult::Requested:
    case LoadResult::Pending:
        return aHeld ? Hold : Wait;
    case LoadResult::Refused:
        return aHeld ? LoadFailed : Refused;
    case LoadResult::Reverting:
        return aFrame.mainMenu ? LoadFailed : Hold;
    case LoadResult::Loaded:
        return Resume;
    case LoadResult::Failed:
        return LoadFailed;
    }
    return LoadFailed;
}

bool LeftForMenu(const PlayFrame& aFrame, bool aInParty) noexcept
{
    return aInParty && aFrame.mainMenu && !aFrame.transferring && !aFrame.changingWorld;
}

HostExit DecideHostExit(const Departure& aExit, const PlayFrame& aFrame, bool aPublished) noexcept
{
    if (aPublished)
        return {true, {}};
    if (!aExit.hostWaitingSince)
        return {false, aFrame.readingItems ? "Close the inventory menu to finish saving the party." : ""};

    constexpr uint64_t kHostExitTimeoutMs = 10000;
    const auto since = *aExit.hostWaitingSince;
    if (aFrame.now >= since && aFrame.now - since >= kHostExitTimeoutMs)
        return {true, HostRecordNotice()};
    return {};
}

std::string_view HostRecordNotice() noexcept
{
    return "The session ended before the party record could be updated. Recent changes may be missing.";
}

DepartureStep DecideDeparture(const Departure& aExit, const PlayFrame& aFrame, bool aGuest, bool aCreating) noexcept
{
    using enum DepartureStep;
    if (aCreating || aFrame.transferring || aFrame.changingWorld)
        return Wait;
    if (!aGuest || aExit.cause == GuestDeparture::MainMenu || (!aFrame.displaced && !aExit.changedRoom))
        return Finish;
    if (aFrame.backup)
        return RestoreBackup;

    const auto elapsed = aFrame.now >= aExit.lastFade ? aFrame.now - aExit.lastFade : 0;
    switch (DecideGuestExit(aExit.cause, {false, aFrame.mainMenu, aExit.fades, elapsed}).step)
    {
    case ExitStep::Finished:
        return Finish;
    case ExitStep::ReturnToMenu:
        return RequestMenu;
    case ExitStep::Stalled:
        return Stalled;
    case ExitStep::Playing:
    case ExitStep::Wait:
        return Wait;
    }
    return Wait;
}

std::string_view LoadRefusalNotice() noexcept
{
    return "Skyrim refused the load. The party is still in the previous world.";
}

std::string_view BackupFailureNotice() noexcept
{
    return "Skyrim could not restore your previous game. Load your own save from the main menu.";
}

bool ReadyForPlay(const PlayFrame& aFrame)
{
    return aFrame.ready && !aFrame.mainMenu && !aFrame.changingWorld && !aFrame.transferring;
}

CaptureProgress ProgressAtFrame(const PlayFrame& aFrame, bool aInParty, bool aGuest)
{
    if (!aInParty || !ReadyForPlay(aFrame))
        return CaptureProgress::Block;
    // Start tracking the installed guest even when inventory readers still prevent a full checkpoint.
    if (aFrame.readingItems)
        return aGuest ? CaptureProgress::StartGuest : CaptureProgress::WaitForItems;
    return aGuest ? CaptureProgress::StartAndRead : CaptureProgress::Read;
}

QuitPlan PlanQuit(const Departure& aExit, const PlayFrame& aFrame, bool aInParty, bool aHeld, bool aGuest, bool aActive)
{
    const bool playing = aInParty && !aHeld && !aFrame.changingWorld;
    return {playing, playing && !aExit.hostWaitingSince,
            !aExit.hostWaitingSince && aGuest && aExit.cause == GuestDeparture::Quit && (aInParty || aActive)};
}

AfterFlush QuitAfterFlush(bool aHosting, GuestDeparture aCause, bool aInParty)
{
    if (aHosting)
        return AfterFlush::Host;
    return aCause == GuestDeparture::Quit && aInParty ? AfterFlush::FinishGuest : AfterFlush::Disconnect;
}

bool EnableInput(const PlayFrame& aFrame, bool aInParty, bool aLeaving, bool aAccepting)
{
    return aInParty && !aLeaving && ReadyForPlay(aFrame) && aAccepting;
}

bool RestorePicker(const PlayFrame& aFrame, bool aGuest, bool aOffer, bool aCreating, bool aChangedRoom)
{
    return aGuest && aOffer && !aCreating && !aChangedRoom && !aFrame.displaced;
}

BackupReturn AfterBackupLoad(LoadResult aResult)
{
    if (aResult == LoadResult::Loaded)
        return BackupReturn::Finish;
    if (aResult == LoadResult::Pending || aResult == LoadResult::Reverting)
        return BackupReturn::Wait;
    return BackupReturn::Warn;
}

uint64_t PendingLobby(uint64_t aPrevious, std::span<const uint64_t> aRequests)
{
    return aRequests.empty() ? aPrevious : aRequests.back();
}
} // namespace Coop
