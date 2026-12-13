#include <algorithm>
#include <join/rules/CharacterMenu.h>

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
} // namespace Coop
