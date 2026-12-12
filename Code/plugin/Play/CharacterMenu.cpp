#include <Play/CharacterMenu.h>
#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <algorithm>
#include <join/rules/Picker.h>

namespace Coop::Runtime
{
namespace
{
// The host assigns the actor life. This handle describes the physical player only during import.
constexpr ActorLife kLocal{SubjectId{0x14}, LifeId{1}};
} // namespace

void CharacterMenu::Notice(JoinReason aReason, std::string_view aText)
{
    ++m_revision;
    m_reason = aReason;
    m_detail = aText;
}

void CharacterMenu::Start(uint64_t aAccount)
{
    Notice(JoinReason::None);
    m_account = aAccount;
    m_current.reset();
    m_created.reset();
    m_local.clear();
    m_rows.clear();
    m_sent = m_offered = false;
}

void CharacterMenu::Stop()
{
    if (m_creating)
        m_creator.Cancel();
    m_session.Leave();
}

void CharacterMenu::Offer()
{
    const auto& offer = m_network.Offer();
    if (!offer)
        return;
    auto& profiles = m_session.Profiles();
    m_local = profiles.Load(m_account);
    if (!m_current && Ready() && !m_created)
    {
        const auto saved = Saves().Archive().Open();
        m_current = profiles.CurrentPlayer(m_account, saved ? &*saved : nullptr, kLocal);
    }
    m_rows = Choices(*offer, m_local, m_current ? &*m_current : nullptr, m_created ? &*m_created : nullptr);
    m_offered = true;
    m_sent = false;
    Notice(JoinReason::None);
}

bool CharacterMenu::Select(const PickRow& aRow)
{
    const auto& offer = m_network.Offer();
    if (!offer)
        return false;
    const auto chosen =
        Pick(aRow, *offer, m_local, m_current ? &*m_current : nullptr, m_created ? &*m_created : nullptr);
    if (!chosen || !m_network.Choose(*chosen))
        return false;
    m_offered = false;
    m_sent = true;
    ++m_revision;
    return true;
}

void CharacterMenu::Create()
{
    if (Ready() && !Saves().HasBackup() && !Saves().BackUp())
    {
        Notice(JoinReason::CreationUnavailable, "Skyrim couldn't save your current game. Try again when you can save.");
        return;
    }
    if (!m_creator.Start())
    {
        Notice(JoinReason::CreationUnavailable);
        return;
    }
    m_creating = true;
    ++m_revision;
}

void CharacterMenu::FinishCreation()
{
    using State = NewCharacter::State;
    if (!m_network.Offer())
        m_creator.Cancel();
    const auto state = m_creator.Pump();
    if (m_creator.Displaced())
        m_session.Displaced();
    if (state == State::Creating)
        return;
    m_creating = false;
    if (!m_network.Offer())
        return;
    if (state == State::Completed)
    {
        m_created = m_session.Profiles().CurrentPlayer(m_account, nullptr, kLocal);
        if (m_created)
        {
            Offer();
            const auto row = std::ranges::find(m_rows, CharacterSourceRow::Created, &PickRow::source);
            if (row != m_rows.end() && Select(*row))
                return;
        }
    }
    Notice(JoinReason::CreationFailed);
    m_session.Leave(GuestDeparture::FailedArrival);
}

void CharacterMenu::Observe()
{
    if (m_creating)
        FinishCreation();
    else if (!m_offered && m_network.Offer())
        Offer();
}

void CharacterMenu::Respond(const JoinDecision& aInput)
{
    switch (aInput.action)
    {
    case JoinAction::Cancel:
        Stop();
        break;
    case JoinAction::Dismiss:
        if (m_network.Offer())
            Notice(JoinReason::None);
        else
            m_dismissed = m_revision;
        break;
    case JoinAction::Choose:
        if (!aInput.character || !Select(*aInput.character))
            Notice(JoinReason::Refused);
        break;
    case JoinAction::Create:
        Create();
        break;
    default:
        break;
    }
}

JoinFacts CharacterMenu::Facts(RoomState aRoom) const
{
    const auto* game = m_network.Playing();
    return {.room = aRoom,
            .hasGame = game != nullptr,
            .hasOffer = m_network.Offer().has_value(),
            .choiceSent = m_sent,
            .hasGuests = m_network.HasGuests(),
            .inGame = Ready(),
            .entry = game ? game->Entry().phase : EntryPhase{},
            .loading = game ? game->Loading() : LoadResult::Playing,
            .creating = m_creating,
            .leaving = m_session.Leaving(),
            .stalled = m_session.Stalled(),
            .reason = m_reason,
            .message = m_detail,
            .rows = m_rows,
            .revision = m_revision,
            .dismissed = m_dismissed};
}
} // namespace Coop::Runtime
