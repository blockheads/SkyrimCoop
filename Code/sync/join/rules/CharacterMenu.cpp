#include <algorithm>
#include <join/rules/CharacterMenu.h>

namespace Coop
{
bool CanPick(const MenuStatus& aStatus) noexcept
{
    // Never treat the gap between two loaded worlds as a start from the main menu.
    return !aStatus.loading && (aStatus.inGame || aStatus.mainMenu);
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

CreationFinish DecideCreationFinish(const CreationUpdate& aUpdate, bool aCancelled, bool aSameOffer) noexcept
{
    if (aUpdate.running)
        return CreationFinish::Wait;
    if (aCancelled)
        return CreationFinish::Cancelled;
    return aSameOffer && aUpdate.completed ? CreationFinish::Capture : CreationFinish::Fail;
}

MenuResponse DecideMenuResponse(const JoinDecision& aInput, const JoinFacts& aFacts,
                                const MenuStatus& aStatus) noexcept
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
    {
        if (!aFacts.inGame || aStatus.hasBackup)
            return Create;
        return aStatus.invalidRecords ? InvalidRecords : BackUp;
    }
    if (aInput.action == JoinAction::Choose && aInput.revision && aInput.character &&
        std::ranges::find(aFacts.rows, *aInput.character) != aFacts.rows.end())
        return Select;
    return Ignore;
}

std::string_view PickerProblem(std::string_view aProblem) noexcept
{
    return aProblem.empty() ? "Skyrim could not read your current character. Try joining again." : aProblem;
}
} // namespace Coop
