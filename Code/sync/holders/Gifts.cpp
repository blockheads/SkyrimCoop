#include <Messages/HolderMessages.h>
#include <core/Session.h>
#include <holders/Holders.h>
#include <holders/rules/Menu.h>

namespace Coop
{
void Holders::GiftNotice(const GiftOffer& aOffer)
{
    switch (ReceiveGift(aOffer, m_lastGift, m_gift, m_pPort != nullptr))
    {
    case GiftNoticeStep::Ignore:
        return;
    case GiftNoticeStep::Cancel:
        if (m_gift)
            m_gift->offer.cancelled = true;
        return;
    case GiftNoticeStep::CancelNext:
        if (m_gift)
            m_gift->next.reset();
        return;
    case GiftNoticeStep::Open:
        m_gift = GiftWindow{aOffer};
        break;
    case GiftNoticeStep::Queue:
        if (m_gift)
            m_gift->next = aOffer;
        break;
    case GiftNoticeStep::Finish:
        m_lastGift = aOffer.ticket;
        return FinishGift(aOffer);
    }
    m_lastGift = aOffer.ticket;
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
    if (!m_gift || !CanPresentGift(m_inputs.size()))
        return;
    auto& window = *m_gift;
    const auto& offer = window.offer;
    auto target = GiftTarget(offer, aView, aSources);
    if (!window.since)
        window.since = aNow;
    const auto plan = PresentGift(window, target, m_open, m_list ? m_list->gift : 0,
                                  m_list && m_list->ready, m_pPort->GiftOpen(), aNow);
    switch (plan.action)
    {
    case GiftAction::Wait:
        return;
    case GiftAction::WaitForMenu:
        window.since.reset();
        return;
    case GiftAction::ReadStock:
        if (!target)
            return;
        // An actor report includes equipment only. GiftMenu takes its list once, at Show.
        if (const auto handle = GiftStock(m_pPort->Read(*target)))
        {
            target->handle = *handle;
            RequestList(aView.local, target, std::make_shared<HolderList>(*handle, offer.ticket));
            window.since = aNow;
        }
        return;
    case GiftAction::Open:
        if (!target || !m_pPort->OpenGift(*target, offer))
            return;
        if (plan.releaseList)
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
    if (plan.releaseList)
        RequestList(aView.local, {}, {});
    if (plan.complete)
        FinishGift(offer);
    m_gift.reset();
    if (plan.next)
        m_gift = GiftWindow{*plan.next};
}

void Holders::EndGift(GameLoop, bool aReplaced)
{
    if (CloseGiftOnExit(m_gift, aReplaced))
        m_pPort->CloseGift();
    m_gift.reset();
}
} // namespace Coop
