#include <algorithm>
#include <join/CharacterMenu.h>
#include <join/rules/Arrival.h>
#include <join/rules/Picker.h>
#include <join/rules/SaveRequests.h>
#include <utility>

namespace Coop
{
void CharacterMenu::Notice(JoinReason aReason, std::string_view aText)
{
    ++m_revision;
    m_reason = aReason;
    m_detail = aText;
}

void CharacterMenu::ClearOffer()
{
    if (m_offer && ExpiresWithOffer(m_reason))
        Notice(JoinReason::None);
    m_offer.reset();
    m_rows.clear();
    m_local.clear();
    m_warning.clear();
    m_waitForItems = false;
}

void CharacterMenu::Reset(MenuPhase aPhase)
{
    ClearOffer();
    m_current.reset();
    m_created.reset();
    m_unreadySince.reset();
    m_phase = aPhase;
}

void CharacterMenu::Start(uint64_t aAccount)
{
    if (BeginChoice(m_phase) == StartChoice::Cancel)
        return Stop();
    Reset(MenuPhase::Waiting);
    m_account = aAccount;
    Notice(JoinReason::None);
}

void CharacterMenu::End(GuestDeparture aCause)
{
    const auto exit = EndChoice(m_phase, aCause);
    if (!exit)
        return;
    Reset(exit->next);
    if (exit->clearReason)
        Notice(JoinReason::None);
    else
        ++m_revision;
    if (exit->cancel)
        m_port.CancelCreation();
    m_port.Leave(aCause);
}

void CharacterMenu::Stop()
{
    End(GuestDeparture::Quit);
}

bool CharacterMenu::SameOffer() const
{
    return m_offer && m_offer == m_port.Offer();
}

void CharacterMenu::Refresh(const MenuStatus& aStatus)
{
    const auto revision = m_revision;
    auto offer = m_port.Offer();
    // Closing the inventory retries only the missing preview on the existing offer.
    const auto plan = RefreshChoice(aStatus, offer == m_offer, m_current.has_value(), m_created.has_value());
    std::vector<Character> local;
    if (plan.profiles)
        local = m_port.LoadProfiles(m_account);
    PlayerCapture capture;
    if (plan.preview)
        capture = m_port.Capture(m_account, CharacterSourceRow::Current);
    if (!CurrentChoice(revision, m_revision, offer && offer == m_port.Offer()))
        return;

    if (plan.profiles)
    {
        m_offer = std::move(offer);
        m_local = std::move(local);
    }
    if (plan.preview)
    {
        const auto preview = CheckPreview(capture, aStatus);
        if (preview.keep)
            m_current = std::move(capture.player);
        m_waitForItems = preview.waitForItems;
        m_warning = preview.warning;
    }
    if (!m_offer)
        return;
    m_rows = Choices(*m_offer, m_local, m_current ? &*m_current : nullptr, m_created ? &*m_created : nullptr);
    m_phase = MenuPhase::Choosing;
    Notice(JoinReason::None);
}

bool CharacterMenu::Select(const PickRow& aRow)
{
    if (!SameOffer() || !m_offer)
        return false;
    const auto choice =
        Pick(aRow, *m_offer, m_local, m_current ? &*m_current : nullptr, m_created ? &*m_created : nullptr);
    const auto revision = m_revision;
    const bool submitted = choice && m_port.Choose(*choice);
    const auto result = SubmittedChoice(submitted, revision, m_revision);
    if (!result.selected)
        return result.reason == JoinReason::None;
    ClearOffer();
    m_phase = result.phase;
    Notice(JoinReason::None);
    m_port.Selected();
    return true;
}

void CharacterMenu::Create()
{
    const auto result = StartedCreation(m_port.StartCreation());
    if (!result.selected)
        return Notice(result.reason);
    m_phase = result.phase;
    ++m_revision;
    m_port.Selected();
}

void CharacterMenu::FailCreation(std::string_view aProblem)
{
    const auto failure = FailedCreation(m_reason);
    if (failure.report)
        Notice(JoinReason::CreationFailed, aProblem);
    End(failure.cause);
}

void CharacterMenu::Pump()
{
    const auto result = m_port.PumpCreation();
    if (result.displaced)
        m_port.Displaced();
    // Pump can reenter Stop. A late successful callback must never select into a new visit.
    switch (DecideCreationFinish(result, m_phase == MenuPhase::Cancelling, SameOffer()))
    {
    case CreationFinish::Wait:
        return;
    case CreationFinish::Cancelled:
        m_phase = MenuPhase::Idle;
        return;
    case CreationFinish::Fail:
        m_phase = MenuPhase::Waiting;
        return FailCreation();
    case CreationFinish::Capture:
        break;
    }

    m_phase = MenuPhase::Waiting;
    const auto revision = m_revision;
    auto capture = m_port.Capture(m_account, CharacterSourceRow::Created);
    const auto step = AfterCreation(revision, m_revision, capture.player.has_value(), SameOffer());
    if (step == CreatedChoice::Ignore)
        return;
    if (step == CreatedChoice::Fail || !capture.player || !m_offer)
        return FailCreation(capture.problem);
    const auto& created = m_created.emplace(std::move(*capture.player));
    const auto rows = Choices(*m_offer, m_local, m_current ? &*m_current : nullptr, &created);
    const auto row = CreatedRow(rows);
    if (!row || !Select(*row))
        FailCreation();
}

void CharacterMenu::Observe()
{
    if (m_phase == MenuPhase::Idle)
        return;
    const auto status = m_port.Status();
    const bool expired = m_unreadySince && Expired(*m_unreadySince, status.now);
    const auto step = DecideOffer(m_phase, status, m_port.Offer().has_value(), SameOffer(), expired);
    if (step != OfferStep::WaitForReady)
        m_unreadySince.reset();
    switch (step)
    {
    case OfferStep::None:
        if (RetryCurrent(status, m_waitForItems, m_reason))
            Refresh(status);
        return;
    case OfferStep::Retire:
        return Reset(MenuPhase::Idle);
    case OfferStep::Clear:
        Reset(MenuPhase::Waiting);
        ++m_revision;
        return;
    case OfferStep::WaitForReady:
        if (!m_unreadySince)
            m_unreadySince = status.now;
        [[fallthrough]];
    case OfferStep::WaitForLoad:
        if (m_phase != MenuPhase::Waiting)
        {
            ClearOffer();
            m_current.reset();
            m_phase = MenuPhase::Waiting;
            ++m_revision;
        }
        return;
    case OfferStep::TimedOut:
        Notice(JoinReason::TimedOut, "Skyrim isn't ready. Try joining again from a loaded game or the main menu.");
        return End(GuestDeparture::FailedArrival);
    case OfferStep::Offer:
        return Refresh(status);
    case OfferStep::LostHost:
        // The connection owns the reason for a lost host. Preserve it through native cleanup.
        return End(GuestDeparture::LostHost);
    case OfferStep::CancelCreation:
        return FailCreation("The host changed worlds during character creation. Ask for a new invite.");
    case OfferStep::Pump:
        return Pump();
    }
}

void CharacterMenu::Respond(const JoinDecision& aInput)
{
    const auto status = m_port.Status();
    const auto response = DecideMenuResponse(aInput, View(RoomState::Connected, status));
    switch (response)
    {
    case MenuResponse::Ignore:
        return;
    case MenuResponse::Stop:
        return Stop();
    case MenuResponse::Dismiss:
        m_dismissed = m_revision;
        return;
    case MenuResponse::Resume:
        return Notice(JoinReason::None);
    case MenuResponse::Select:
    case MenuResponse::Create:
        break;
    }

    auto choice = PrepareChoice(response, DecideBackup(status, m_created.has_value()), status.hasBackup);
    if (choice.forget)
        m_port.ForgetBackup();
    if (choice.save)
    {
        const auto revision = m_revision;
        const bool saved = m_port.BackUp();
        choice = AfterChoiceBackup(response, saved, revision, m_revision, SameOffer());
    }
    if (choice.reason != JoinReason::None)
        return Notice(choice.reason, choice.warning);
    if (choice.stop)
        return;
    if (choice.create)
        return Create();
    if (!aInput.character || !Select(*aInput.character))
        Notice(JoinReason::Refused);
}

JoinFacts CharacterMenu::View(RoomState aRoom, const MenuStatus& aStatus) const
{
    const auto [offered, message] =
        DisplayChoice(m_phase, aStatus, SameOffer(), m_reason, m_unreadySince.has_value(), m_detail, m_warning);
    return {.room = aRoom,
            .hasGame = aStatus.hasGame,
            .hasOffer = offered,
            .choiceSent = m_phase == MenuPhase::Sent,
            .hasGuests = aStatus.hasGuests,
            .inGame = aStatus.inGame,
            .mainMenu = aStatus.mainMenu,
            .readingItems = aStatus.readingItems,
            .entry = aStatus.entry,
            .loading = aStatus.worldLoad,
            .creating = Creating(),
            .leaving = aStatus.leaving,
            .stalled = aStatus.stalled,
            .unverifiedCallers = aStatus.unverifiedCallers,
            .reason = m_reason,
            .message = message,
            .rows = m_rows,
            .revision = m_revision,
            .dismissed = m_dismissed};
}

JoinFacts CharacterMenu::Facts(RoomState aRoom) const
{
    return View(aRoom, m_port.Status());
}
} // namespace Coop
