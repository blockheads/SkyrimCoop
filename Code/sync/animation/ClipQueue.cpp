#include <animation/ClipQueue.h>
#include <animation/rules/Replay.h>
#include <utility>

namespace Coop
{
std::shared_ptr<ClipTicket> ClipQueue::Request(const ActorKey& aKey, const ClipSet& aClip)
{
    auto& slot = m_slots[{aKey.form, aClip.slot}];
    auto ticket = std::make_shared<ClipTicket>();
    if (const auto waiting = slot.next.ticket.lock())
        waiting->result = ClipResult::Superseded;
    slot.next = {aKey, aClip, ticket};
    return ticket;
}

bool ClipQueue::Slot::Finish(AnimationPort& aPort)
{
    if (!token)
        return true;
    // A newer owner point may have dropped the only ticket for this exact file set.
    // Keep the reader and its callback alive. Only the consumer changes.
    if (current.ticket.expired() && current.key == next.key && current.clip == next.clip)
        current = std::exchange(next, {});
    const auto result = aPort.PollClips(token);
    if (!result)
        return false;
    const auto ticket = current.ticket.lock();
    const auto& key = current.key;
    const bool bind = ticket && *result && CanBind(key, aPort.ObserveGraph(key.world, key.body));
    const bool bound = bind && aPort.BindClips(key, current.clip, HolderOf(current.clip), *result);
    if (*result && !bound)
        aPort.ReleaseClips(*result);
    if (ticket)
        ticket->result = bound ? ClipResult::Bound : ClipResult::Failed;
    token = 0;
    return true;
}

void ClipQueue::BetweenFrames(AnimationPort& aPort)
{
    for (auto it = m_slots.begin(); it != m_slots.end();)
    {
        auto& slot = it->second;
        if (!slot.Finish(aPort))
        {
            ++it;
            continue;
        }
        const auto waiting = slot.next.ticket.lock();
        const auto& key = slot.next.key;
        if (!waiting || !CanBind(key, aPort.ObserveGraph(key.world, key.body)))
        {
            if (waiting)
                waiting->result = ClipResult::Failed;
            it = m_slots.erase(it);
            continue;
        }
        slot.current = std::exchange(slot.next, {});
        const auto request = aPort.QueueClips(slot.current.key, slot.current.clip);
        slot.token = request.value_or(0);
        // An event without files has nothing to wait for, as in Skyrim's own action (39625).
        if (!slot.token)
            waiting->result = request ? ClipResult::Bound : ClipResult::Failed;
        ++it;
    }
}

void ClipQueue::Shutdown(AnimationPort& aPort)
{
    for (auto& [id, slot] : m_slots)
    {
        if (const auto ticket = slot.current.ticket.lock(); slot.token && ticket)
            ticket->result = ClipResult::Superseded;
        if (const auto waiting = slot.next.ticket.lock())
            waiting->result = ClipResult::Superseded;
    }
    m_slots.clear();
    aPort.StopAnimation();
}
} // namespace Coop
