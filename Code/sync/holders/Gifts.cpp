#include <Messages/HolderMessages.h>
#include <core/Session.h>
#include <holders/Holders.h>
#include <holders/rules/Transfer.h>

namespace Coop
{
void Holders::GiftNotice(const GiftOffer& aOffer)
{
    if (aOffer.cancelled)
    {
        if (m_gift && m_gift->offer.ticket == aOffer.ticket)
            m_gift->offer.cancelled = true;
        if (m_gift && m_gift->next && m_gift->next->ticket == aOffer.ticket)
            m_gift->next.reset();
        return;
    }
    if (aOffer.ticket <= m_lastGift)
        return;
    m_lastGift = aOffer.ticket;
    if (!m_pPort)
        return FinishGift(aOffer);
    if (!m_gift)
        m_gift = GiftWindow{aOffer};
    else if (m_gift->offer.cancelled && !m_gift->next)
        m_gift->next = aOffer;
    else
        FinishGift(aOffer);
}

void Holders::FinishGift(const GiftOffer& aOffer)
{
    // Close uses the same sender, press counter and queue as all the preceding selections.
    HolderRequest close{aOffer.picker, {aOffer.provider.actor, aOffer.provider.life}, ++m_press};
    close.gift = aOffer.ticket;
    m_session.Send(MessageFrom<RequestHolder>(close));
}

void Holders::ShowGift(const CopyView& aView, std::span<const ActorSource> aSources, uint64_t aNow)
{
    if (!m_gift)
        return;
    auto& window = *m_gift;
    const auto& offer = window.offer;
    auto target = GiftTarget(offer, aView, aSources);
    if (!window.since)
        window.since = aNow;
    const bool listed = m_list && m_list->gift == offer.ticket;
    auto ready = GiftReady::Missing;
    if (target)
    {
        // The host already has the NPC's real inventory. A copy needs the supplier's list.
        ready = target->copy ? GiftReady::Copy : GiftReady::Stock;
        if (listed)
            ready = m_list->ready && m_open && m_open->copy == target->copy ? GiftReady::Stock : GiftReady::Reading;
        else if (m_open)
            ready = GiftReady::Busy;
    }
    switch (NextGiftStep(window, ready, m_pPort->GiftOpen(), aNow))
    {
    case GiftAction::Wait:
        return;
    case GiftAction::WaitForMenu:
        window.since.reset();
        return;
    case GiftAction::ReadStock:
        // An actor report includes equipment only. GiftMenu takes its list once, at Show.
        if (target && !m_open)
        {
            const auto local = m_pPort->Read(*target);
            if (!local || !local->handle)
                return;
            target->handle = local->handle;
            RequestList(aView.local, target, std::make_shared<HolderList>(local->handle, offer.ticket));
            window.since = aNow;
        }
        return;
    case GiftAction::Open:
        if (!target || !m_pPort->OpenGift(*target, offer))
            return;
        if (listed)
            RequestList(aView.local, {}, {});
        window.step = GiftStep::Opening;
        window.since = aNow;
        return;
    case GiftAction::Showing:
        window.step = GiftStep::Open;
        return;
    case GiftAction::Hide:
        m_pPort->CloseGift();
        window.step = GiftStep::Hiding;
        return;
    case GiftAction::Drain:
        // Job_UI can select and close after GameInput::Deliver. Keep this ticket through the next Send.
        window.step = GiftStep::Draining;
        return;
    case GiftAction::Finish:
        break;
    }
    if (listed)
        RequestList(aView.local, {}, {});
    if (!offer.cancelled)
        FinishGift(offer);
    const auto next = window.next;
    m_gift.reset();
    if (next)
        m_gift = GiftWindow{*next};
}

void Holders::EndGift(GameLoop, bool aReplaced)
{
    if (m_gift && !aReplaced && (m_gift->step == GiftStep::Opening || m_gift->step == GiftStep::Open))
        m_pPort->CloseGift();
    m_gift.reset();
}
} // namespace Coop
