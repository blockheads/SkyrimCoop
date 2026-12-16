#include <Messages/HolderMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <scripts/Scripts.h>
#include <scripts/rules/Waits.h>
#include <utility>

namespace Coop
{
ScriptPost ScriptCallbacks::WaitForGift(WaitingStack aStack, const ScriptCause& aCause, uint32_t aProvider,
                                        GiftOffer aOffer)
{
    const auto view = View();
    const auto owner = aCause.line.player;
    aOffer.picker = aCause.line.character;
    if (const auto* body = Find(view->targets, aProvider))
        aOffer.provider = *body;
    const std::lock_guard lock(m_lock);
    if (m_closed)
        return *m_closed;
    if (!AdmitGift(*view, aStack, aCause, aProvider, aOffer, m_gifts))
        return ScriptPost::Refused;
    aOffer.ticket = ++m_ticket;
    m_gifts.emplace(owner, GiftWait{aStack, aOffer, aProvider});
    return ScriptPost::Queued;
}

void ScriptCallbacks::RequestGiftClose()
{
    const bool sightPending = sight.Waiting();
    const std::lock_guard lock(m_lock);
    if (SaveScripts(Waiting(), sightPending, false, 0).requestClose)
        m_saveThrough = m_ticket;
}

bool ScriptCallbacks::PreparePublication(bool aReady)
{
    const bool sightPending = sight.Waiting();
    const std::lock_guard lock(m_lock);
    const auto plan = SaveScripts(Waiting(), sightPending, aReady, std::exchange(m_saveThrough, 0));
    if (plan.closeThrough)
        CloseGiftsThrough(plan.closeThrough);
    return plan.publish;
}

void ScriptCallbacks::InterruptGifts()
{
    const std::lock_guard lock(m_lock);
    CloseGiftsThrough(m_ticket);
}

void ScriptCallbacks::CloseGiftsThrough(uint64_t aTicket)
{
    for (auto& [_, wait] : m_gifts)
        wait.step = CloseGift(wait, aTicket);
}

std::optional<GiftOffer> Scripts::GiftFor(GameLoop, PlayerId aPlayer) const
{
    const std::lock_guard lock(m_input->m_lock);
    return ShowingGift(Find(m_input->m_gifts, aPlayer));
}

void Scripts::RecordGift(GameLoop, PlayerId aPlayer, GiftProgress aProgress)
{
    const std::lock_guard lock(m_input->m_lock);
    auto* wait = Find(m_input->m_gifts, aPlayer);
    if (const auto next = CreditGift(wait, aProgress))
        *wait = *next;
}

void Scripts::Gifts(GameLoop, const CopyView* apActors)
{
    const auto view = m_input->View();
    std::vector<std::pair<PlayerId, GiftOffer>> send;
    std::vector<std::pair<WaitingStack, int32_t>> resume;
    {
        const std::lock_guard lock(m_input->m_lock);
        auto& waits = m_input->m_gifts;
        for (auto it = waits.begin(); it != waits.end();)
        {
            auto& [player, wait] = *it;
            const auto step = DeliverGift(*view, apActors, m_input->m_closed, player, wait);
            if (step.send)
            {
                send.emplace_back(player, wait.offer);
                wait.step = ScriptGiftStep::Showing;
            }
            if (step.keep)
            {
                ++it;
                continue;
            }
            if (step.cancel)
            {
                wait.offer.cancelled = true;
                send.emplace_back(player, wait.offer);
            }
            if (step.resume)
                resume.emplace_back(wait.stack, wait.value);
            it = waits.erase(it);
        }
    }
    // A VM return can run another gift line immediately.
    for (const auto& [player, offer] : send)
        HostOutput(m_session).SendTo(player, MessageFrom<NotifyGiftMenu>(offer));
    if (m_port)
        for (const auto& [stack, value] : resume)
            m_port->ReturnNumber(stack, value);
}
} // namespace Coop
