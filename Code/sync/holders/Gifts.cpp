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
        return;
    }
    if (aOffer.ticket <= m_lastGift)
        return;
    m_lastGift = aOffer.ticket;
    if (!m_pPort || m_gift)
        return FinishGift(aOffer);
    m_gift = GiftWindow{aOffer};
}

void Holders::FinishGift(const GiftOffer& aOffer)
{
    // Close uses the same sender, press counter and queue as all the preceding selections.
    HolderRequest close{aOffer.picker, {aOffer.provider.actor, aOffer.provider.life}, ++m_press};
    close.gift = aOffer.ticket;
    m_session.Send(MessageFrom<RequestHolder>(close));
}

void Holders::ShowGift(const CopyView& aView, uint64_t aNow)
{
    auto& window = *m_gift;
    const auto& offer = window.offer;
    const auto target = LocalTarget({offer.provider.actor, offer.provider.life}, aView);
    if (!window.since)
        window.since = aNow;
    const bool ready = aView.local == offer.picker && target && target->copy;
    switch (NextGiftStep(window, ready, m_pPort->GiftOpen(), aNow))
    {
    case GiftAction::Wait:
        return;
    case GiftAction::Open:
        if (m_pPort->OpenGift(*target->copy, offer))
        {
            window.step = GiftStep::Opening;
            window.since = aNow;
        }
        return;
    case GiftAction::Showing:
        window.step = GiftStep::Open;
        return;
    case GiftAction::Hide:
        m_pPort->CloseGift();
        break;
    case GiftAction::Finish:
        break;
    }
    if (!offer.cancelled)
        FinishGift(offer);
    m_gift.reset();
}

void Holders::EndGift(GameLoop, bool aReplaced)
{
    if (m_gift && !aReplaced && m_gift->step != GiftStep::WaitingForCopy)
        m_pPort->CloseGift();
    m_gift.reset();
}
} // namespace Coop
