#include <Messages/InventoryMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <core/Session.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Hand.h>
#include <inventory/rules/Objects.h>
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
    // Every pose of a drain goes out in order, not only the newest: a copy plays each.
    auto moved = m_moved.Drain();
    std::ranges::stable_sort(moved, {}, &Pose::tick);
    std::map<SubjectId, uint64_t> sent;
    for (const auto& pose : moved)
    {
        auto& last = sent[pose.object];
        if (pose.tick <= last || !AcceptPose(Find(m_view.objects, pose.object), m_view.player, pose))
            continue;
        last = pose.tick;
        m_session.SendPose(MessageFrom<RequestPose>(pose));
    }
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

void Inventory::PlacedPicked(SubjectId aObject)
{
    if (aObject != SubjectId{})
        m_picks.insert(aObject);
}

void Inventory::ArmHostPick(SubjectId aObject)
{
    // A tracked item (moved, dropped, held) has the host's record instead. A pending tap keeps its own step.
    const auto pick = m_hostPicks.find(aObject);
    if (pick == m_hostPicks.end() || m_view.objects.contains(aObject))
        return;
    auto& work = m_objects[aObject];
    if (std::holds_alternative<std::monostate>(work.step) || std::holds_alternative<HostPick>(work.step))
    {
        work.step = HostPick{pick->second};
        work.waiting = false;
    }
}

void Inventory::OnObject(const LooseItem& aItem)
{
    const auto id = aItem.object;
    auto* work = Find(m_objects, id);
    const auto update = DecideObject(m_view.player, Find(m_view.objects, id), aItem, work);
    if (!update)
        return;
    if (aItem.drop && aItem.present && !m_view.objects.contains(id))
        m_landings.emplace(id, aItem);
    m_view.objects[id] = aItem;
    switch (update->action)
    {
    case ObjectAction::Keep:
        return;
    case ObjectAction::Remove:
        m_objects[id] = {RemoveReference{}};
        return;
    case ObjectAction::Place:
        m_objects[id].placement = Placement::Pending;
        return;
    case ObjectAction::ClearHand:
        work = &m_objects[id];
        if (m_hand && m_hand->object == id)
            work->step = ReleaseHand{*m_hand};
        break;
    case ObjectAction::Confirm:
        if (update->release)
            LetGo(*update->release);
        break;
    }
    if (work)
    {
        work->claim.reset();
        work->placement = update->afterRelease;
        work->waiting = false;
    }
}

void Inventory::ObserveHand(uint64_t aNow)
{
    auto* grips = m_port.Grips();
    if (!grips || !m_session.AcceptingInput())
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
