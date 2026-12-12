#include <Messages/InventoryMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <core/Session.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Take.h>
#include <utility>

namespace Coop
{
void Inventory::Moved(WorldId aWorld, const Pose& aPose)
{
    if (aWorld == m_view.world)
        m_moved.Post(aPose);
}

void Inventory::SendMotion()
{
    std::map<SubjectId, Pose> latest;
    for (const auto& pose : m_moved.Drain())
    {
        if (!AcceptPose(Find(m_view.objects, pose.object), m_view.player, pose))
            continue;
        auto& current = latest[pose.object];
        if (pose.tick > current.tick)
            current = pose;
    }
    for (const auto& [id, pose] : latest)
        m_session.SendPose(MessageFrom<RequestPose>(pose));
}

void Inventory::Sample(SubjectId aObject, GripPort& aPort, uint64_t aNow)
{
    const auto* item = Find(m_view.objects, aObject);
    if (const auto position = aPort.Position(aObject))
        if (auto next = NextSample(item, m_view.player, *position, m_sample, aNow - std::min(aNow, m_sentAt)))
        {
            m_sentAt = aNow;
            m_sample = *next;
            Moved(m_view.world, *next);
        }
}

void Inventory::Released(SubjectId aObject, GripPort& aPort)
{
    const auto* item = Find(m_view.objects, aObject);
    const auto last = std::exchange(m_sample, {});
    const auto position = aPort.Position(aObject);
    if (item && item->grip && item->grip->writer == m_view.player)
    {
        // The last sample may still be in flight or lost. Carry it on the reliable release.
        const auto rest = position ? NextSample(item, m_view.player, *position, last) : std::nullopt;
        LetGo(rest.value_or(last.value_or(item->pose)));
    }
    else if (auto* work = Find(m_objects, aObject); work && work->claim)
    {
        auto rest = position.value_or(item ? item->pose : Pose{aObject});
        rest.tick = position ? 1 : 0;
        work->claim->released = rest;
    }
}

void Inventory::LetGo(const Pose& aRest)
{
    m_session.Send(MessageFrom<RequestRelease>({m_actor, aRest}));
}

void Inventory::OnObject(const LooseItem& aItem)
{
    const auto id = aItem.object;
    const auto* previous = Find(m_view.objects, id);
    if ((previous && !previous->present) || !aItem.pose.WellFormed() || (aItem.pose.tick && aItem.pose.object != id))
        return;

    auto* work = Find(m_objects, id);
    const auto* claim = work && work->claim ? &*work->claim : nullptr;
    const auto step = ResolveGrip(m_view.player, previous, aItem, claim);
    const bool local = aItem.grip ? aItem.grip->writer == m_view.player
                                  : previous && previous->grip && previous->grip->writer == m_view.player;
    m_view.objects[id] = aItem;
    if (!aItem.present)
    {
        m_objects[id] = {Remove{}};
        return;
    }
    if (aItem.pose.tick && !local)
        m_objects[id].placement = Placement::Pending;
    switch (step)
    {
    case GripStep::Keep:
        return;
    case GripStep::Clear:
        if (m_hand && m_hand->object == id)
            m_objects[id].step = ReleaseHand{*m_hand};
        break;
    case GripStep::Release: {
        if (!claim || !claim->released || !aItem.grip)
            break;
        auto rest = *claim->released;
        rest.action = aItem.grip->action;
        LetGo(rest);
        break;
    }
    case GripStep::Confirm:
        break;
    }
    if (work)
    {
        work->claim.reset();
        work->placement = Placement::None;
        work->waiting = false;
    }
}

void Inventory::ObserveHand(uint64_t aNow)
{
    auto* grips = m_port.Grips();
    if (!grips || m_presenting || !m_session.AcceptingInput())
        return;
    const auto now = grips->Hand();
    if (now == m_hand)
    {
        if (now)
            Sample(now->object, *grips, aNow);
        return;
    }
    if (const auto old = std::exchange(m_hand, {}))
        Released(old->object, *grips);
    if (!now)
        return;

    // The native Activate handler already tried this grab. Never run its spring setup twice.
    // The host has one hand per player. Send the previous grant's release before a claim for any object.
    const bool pending = std::ranges::any_of(m_objects, [](const auto& aRow) { return aRow.second.claim.has_value(); });
    switch (DecideHand(m_view.player, Find(m_view.objects, now->object), pending))
    {
    case HandStep::Claim:
        m_hand = now;
        m_objects[now->object].claim = Attempt{++m_number};
        m_session.Send(MessageFrom<RequestGrab>({now->object, m_actor, m_number}));
        break;
    case HandStep::Release:
        grips->ReleaseGrip(*now);
        break;
    case HandStep::Wait:
        // Leave this press unclaimed until the old grant and its reliable release have both arrived.
        break;
    }
}
} // namespace Coop
