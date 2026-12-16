#include <algorithm>
#include <join/rules/CharacterMenu.h>
#include <join/rules/Picker.h>

namespace Coop
{
bool CanPick(const MenuStatus& aStatus) noexcept
{
    // Never treat the gap between two loaded worlds as a start from the main menu.
    return !aStatus.loading && (aStatus.inGame || aStatus.mainMenu);
}

bool ExpiresWithOffer(JoinReason aReason) noexcept
{
    return aReason == JoinReason::Refused || aReason == JoinReason::CreationUnavailable;
}

OfferStep DecideOffer(MenuPhase aPhase, const MenuStatus& aStatus, bool aOffered, bool aSameOffer,
                      bool aExpired) noexcept
{
    using enum OfferStep;
    if (aPhase == MenuPhase::Idle)
        return None;
    if (aPhase == MenuPhase::Cancelling)
        return Pump;
    if (aPhase == MenuPhase::Creating)
    {
        if (!aOffered || aStatus.leaving)
            return LostHost;
        if (!aSameOffer)
            return CancelCreation;
        return Pump;
    }
    // Once a seat is assigned, no further catalogue can arrive on this connection.
    if (aStatus.hasGame || aStatus.leaving)
        return Retire;
    if (!aOffered)
        return aPhase == MenuPhase::Choosing ? Clear : None;

    if (aStatus.loading)
        return WaitForLoad;
    if (!CanPick(aStatus))
        return aExpired ? TimedOut : WaitForReady;
    return aSameOffer ? None : Offer;
}

bool RetryCurrent(const MenuStatus& aStatus, bool aWaitingForItems, JoinReason aReason) noexcept
{
    return aWaitingForItems && !aStatus.readingItems && aStatus.inGame && aReason == JoinReason::None;
}

CreationFinish DecideCreationFinish(const CreationUpdate& aUpdate, bool aCancelled, bool aSameOffer) noexcept
{
    if (aUpdate.running)
        return CreationFinish::Wait;
    if (aCancelled)
        return CreationFinish::Cancelled;
    return aSameOffer && aUpdate.completed ? CreationFinish::Capture : CreationFinish::Fail;
}

MenuResponse DecideMenuResponse(const JoinDecision& aInput, const JoinFacts& aFacts) noexcept
{
    using enum MenuResponse;
    if (aFacts.leaving || (aInput.revision && *aInput.revision != aFacts.revision))
        return Ignore;
    if (aInput.action == JoinAction::Cancel)
        return Stop;
    if (aFacts.creating)
        return Ignore;
    if (aInput.action == JoinAction::Dismiss)
        return aFacts.hasOffer ? Resume : Dismiss;
    if (!aFacts.hasOffer || aFacts.choiceSent || aFacts.reason != JoinReason::None)
        return Ignore;
    if (aInput.action == JoinAction::Create)
        return Create;
    if (aInput.action == JoinAction::Choose && aInput.revision && aInput.character &&
        std::ranges::find(aFacts.rows, *aInput.character) != aFacts.rows.end())
        return Select;
    return Ignore;
}

BackupStep DecideBackup(const MenuStatus& aStatus, bool aCreated) noexcept
{
    // A new offer can arrive while still playing solo, or in the temporary creation room.
    if (aCreated)
        return BackupStep::Keep;
    if (aStatus.inGame)
        return aStatus.invalidRecords ? BackupStep::InvalidRecords : BackupStep::Take;
    return aStatus.hasBackup ? BackupStep::Forget : BackupStep::Keep;
}

std::string_view PickerProblem(std::string_view aProblem) noexcept
{
    return aProblem.empty() ? "Skyrim could not read your current character. Try joining again." : aProblem;
}

bool InCreation(MenuPhase aPhase)
{
    return aPhase == MenuPhase::Creating || aPhase == MenuPhase::Cancelling;
}

StartChoice BeginChoice(MenuPhase aPhase)
{
    return InCreation(aPhase) ? StartChoice::Cancel : StartChoice::Start;
}

std::optional<MenuExit> EndChoice(MenuPhase aPhase, GuestDeparture aCause)
{
    if (aPhase == MenuPhase::Cancelling)
        return {};
    const bool cancel = InCreation(aPhase);
    return MenuExit{cancel ? MenuPhase::Cancelling : MenuPhase::Idle, aCause == GuestDeparture::Quit, cancel};
}

MenuRefresh RefreshChoice(const MenuStatus& aStatus, bool aSame, bool aCurrent, bool aCreated)
{
    return {!aSame, aStatus.inGame && !aCurrent && !aCreated};
}

PreviewResult CheckPreview(const PlayerCapture& aCapture, const MenuStatus& aStatus)
{
    if (aCapture.player && DescribeCharacter(*aCapture.player))
        return {.keep = true};
    return {false, aStatus.readingItems, PickerProblem(aCapture.problem)};
}

bool CurrentChoice(uint64_t aRevision, uint64_t aCurrent, bool aSameOffer)
{
    return aRevision == aCurrent && aSameOffer;
}

MenuTransition StartedCreation(bool aStarted)
{
    if (!aStarted)
        return {MenuPhase::Choosing, JoinReason::CreationUnavailable};
    return {MenuPhase::Creating, JoinReason::None, true};
}

MenuTransition SubmittedChoice(bool aSelected, uint64_t aRevision, uint64_t aCurrent)
{
    if (!aSelected)
        return {MenuPhase::Choosing, JoinReason::Refused};
    // Choose may consume the offer and reenter Stop.
    return {MenuPhase::Sent, JoinReason::None, aRevision == aCurrent};
}

CreationFailure FailedCreation(JoinReason aPrevious)
{
    return {aPrevious == JoinReason::None, GuestDeparture::FailedArrival};
}

CreatedChoice AfterCreation(uint64_t aRevision, uint64_t aCurrent, bool aCaptured, bool aSameOffer)
{
    if (aRevision != aCurrent)
        return CreatedChoice::Ignore;
    return aCaptured && aSameOffer ? CreatedChoice::Select : CreatedChoice::Fail;
}

std::optional<PickRow> CreatedRow(std::span<const PickRow> aRows)
{
    const auto it = std::ranges::find(aRows, CharacterSourceRow::Created, &PickRow::source);
    if (it == aRows.end())
        return {};
    return *it;
}

ChoicePlan PrepareChoice(MenuResponse aResponse, BackupStep aBackup, bool aHasBackup)
{
    const bool create = aResponse == MenuResponse::Create;
    if (aBackup == BackupStep::InvalidRecords)
        return {.stop = true, .reason = create ? JoinReason::CreationUnavailable : JoinReason::Refused,
                .warning = "SkyrimCoop can't read this save's party record. Load another save or join from the main "
                           "menu."};
    return {false, aBackup != BackupStep::Keep && aHasBackup, aBackup == BackupStep::Take, create};
}

ChoicePlan AfterChoiceBackup(MenuResponse aResponse, bool aSaved, uint64_t aRevision,
                             uint64_t aCurrent, bool aSameOffer)
{
    if (!CurrentChoice(aRevision, aCurrent, aSameOffer))
        return {.stop = true};
    const bool create = aResponse == MenuResponse::Create;
    if (!aSaved)
        return {.stop = true, .reason = create ? JoinReason::CreationUnavailable : JoinReason::Refused,
                .warning = "Skyrim couldn't save your current game. Try again when you can save."};
    return {.create = create};
}

ChoiceDisplay DisplayChoice(MenuPhase aPhase, const MenuStatus& aStatus, bool aSameOffer, JoinReason aReason,
                            bool aWaiting, std::string_view aDetail, std::string_view aWarning)
{
    const bool offered = aPhase == MenuPhase::Choosing && CanPick(aStatus) && aSameOffer;
    if (aReason == JoinReason::None)
    {
        if (offered)
            return {true, aWarning};
        if (aPhase == MenuPhase::Waiting && (aStatus.loading || aWaiting))
            return {false, "Waiting for Skyrim to finish loading your game..."};
    }
    return {offered, aDetail};
}
} // namespace Coop
