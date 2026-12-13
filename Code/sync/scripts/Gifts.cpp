#include <Messages/HolderMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <party/rules/Payment.h>
#include <scripts/Scripts.h>
#include <scripts/rules/Invocation.h>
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
    const bool allowed = aStack.number && aStack.instance && aStack.vm && aCause.world == view->world &&
                         !aCause.departed && GiftParticipants(*view, owner, aOffer, aProvider);
    const std::lock_guard lock(m_lock);
    if (m_closed)
        return *m_closed;
    if (!allowed || m_gifts.contains(owner) ||
        std::ranges::any_of(m_gifts, [&](const auto& row) { return row.second.stack == aStack; }))
        return ScriptPost::Refused;
    aOffer.ticket = ++m_ticket;
    m_gifts.emplace(owner, GiftWait{aStack, aOffer, aProvider});
    return ScriptPost::Queued;
}

void ScriptCallbacks::RequestGiftClose()
{
    if (sight.Waiting())
        return;
    const std::lock_guard lock(m_lock);
    if (!m_gifts.empty() && !PendingWork())
        m_saveThrough = m_ticket;
}

bool ScriptCallbacks::PreparePublication(bool aReady)
{
    const bool ready = aReady && !sight.Waiting();
    const std::lock_guard lock(m_lock);
    const auto through = std::exchange(m_saveThrough, 0);
    if (!ready || PendingWork())
        return false;
    // Honor an explicit request only when these windows are the last obstacle.
    if (through)
        CloseGiftsThrough(through);
    return m_gifts.empty();
}

void ScriptCallbacks::InterruptGifts()
{
    const std::lock_guard lock(m_lock);
    CloseGiftsThrough(m_ticket);
}

void ScriptCallbacks::CloseGiftsThrough(uint64_t aTicket)
{
    for (auto& [_, wait] : m_gifts)
    {
        if (wait.offer.ticket > aTicket)
            continue;
        if (wait.step == GiftStep::Pending)
            wait.step = GiftStep::Closed;
        else if (wait.step == GiftStep::Showing)
            wait.step = GiftStep::Interrupted;
    }
}

std::optional<GiftOffer> Scripts::GiftFor(GameLoop, PlayerId aPlayer) const
{
    const std::lock_guard lock(m_input->m_lock);
    const auto* wait = Find(m_input->m_gifts, aPlayer);
    if (!wait || wait->step != ScriptCallbacks::GiftStep::Showing)
        return {};
    return wait->offer;
}

void Scripts::RecordGift(GameLoop, PlayerId aPlayer, GiftProgress aProgress)
{
    using Step = ScriptCallbacks::GiftStep;
    const std::lock_guard lock(m_input->m_lock);
    auto* wait = Find(m_input->m_gifts, aPlayer);
    // A save request can arrive inside the native transfer. Its observed part still counts.
    if (!wait || wait->offer.ticket != aProgress.ticket ||
        (wait->step != Step::Showing && wait->step != Step::Interrupted))
        return;
    wait->value = AddGiftValue(wait->value, aProgress.value);
    if (aProgress.closed)
        wait->step = Step::Closed;
}

void Scripts::Gifts(GameLoop, const CopyView* apActors)
{
    using Step = ScriptCallbacks::GiftStep;
    const auto view = m_input->View();
    std::vector<std::pair<PlayerId, GiftOffer>> send;
    std::vector<std::pair<WaitingStack, int32_t>> resume;
    {
        const std::lock_guard lock(m_input->m_lock);
        auto& waits = m_input->m_gifts;
        for (auto it = waits.begin(); it != waits.end();)
        {
            auto& [player, wait] = *it;
            const bool live = apActors && !m_input->m_closed && apActors->LivingNpc(wait.offer.provider) &&
                              GiftParticipants(*view, player, wait.offer, wait.form);
            if (live && (wait.step == Step::Pending || wait.step == Step::Showing))
            {
                if (wait.step == Step::Pending)
                {
                    send.emplace_back(player, wait.offer);
                    wait.step = Step::Showing;
                }
                ++it;
                continue;
            }
            if (!m_input->m_closed &&
                (wait.step == Step::Showing || wait.step == Step::Interrupted || wait.step == Step::Abandoned))
            {
                wait.offer.cancelled = true;
                send.emplace_back(player, wait.offer);
            }
            if (m_input->m_closed != ScriptPost::Replaced && wait.step != Step::Abandoned)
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
