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

void ClipQueue::Reader::Loaded(uint64_t aSet)
{
    set = aSet;
    called.store(true, std::memory_order_release);
    called.notify_one();
}

void ClipQueue::Reader::Start(AnimationPort& aPort)
{
    // Own the callback before QueueClips. The file manager borrows both raw addresses.
    if (!aPort.QueueClips(request.key, request.clip, lock, *this))
        Loaded(0);
}

bool ClipQueue::Reader::Finish(AnimationPort& aPort)
{
    if (!called.load(std::memory_order_acquire) || !lock.Released())
        return false;
    const auto ticket = request.ticket.lock();
    const auto& key = request.key;
    const bool bind = ticket && set && CanBind(key, aPort.ObserveGraph(key.world, key.body));
    const bool bound = bind && aPort.BindClips(key, request.clip, set);
    if (set && !bound)
        aPort.ReleaseClips(set);
    if (ticket)
        ticket->result = bound ? ClipResult::Bound : ClipResult::Failed;
    return true;
}

void ClipQueue::BetweenFrames(AnimationPort& aPort)
{
    for (auto it = m_slots.begin(); it != m_slots.end();)
    {
        auto& slot = it->second;
        if (slot.reader && !slot.reader->Finish(aPort))
        {
            ++it;
            continue;
        }
        slot.reader.reset();
        const auto waiting = slot.next.ticket.lock();
        const auto& key = slot.next.key;
        if (!waiting || !CanBind(key, aPort.ObserveGraph(key.world, key.body)))
        {
            if (waiting)
                waiting->result = ClipResult::Failed;
            it = m_slots.erase(it);
            continue;
        }
        slot.reader = std::make_unique<Reader>();
        slot.reader->request = std::exchange(slot.next, {});
        slot.reader->Start(aPort);
        ++it;
    }
}

void ClipQueue::Reader::Retire(AnimationPort& aPort)
{
    // Teardown only. A worker may already hold the two pointers and be absent from the queue.
    called.wait(false, std::memory_order_acquire);
    {
        // The callback publishes its result before the file job releases the requester lock.
        const std::lock_guard finished(lock);
    }
    if (set)
        aPort.ReleaseClips(set);
    if (const auto ticket = request.ticket.lock())
        ticket->result = ClipResult::Superseded;
}

void ClipQueue::Shutdown(AnimationPort& aPort)
{
    aPort.DrainClipReaders();
    for (auto& [id, slot] : m_slots)
    {
        if (slot.reader)
            slot.reader->Retire(aPort);
        if (const auto waiting = slot.next.ticket.lock())
            waiting->result = ClipResult::Superseded;
    }
    m_slots.clear();
}
} // namespace Coop
