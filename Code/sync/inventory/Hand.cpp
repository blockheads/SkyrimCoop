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
    std::map<SubjectId, Pose> latest;
    for (const auto& pose : m_moved.Drain())
    {
        if (NewerHandPose(Find(m_view.objects, pose.object), m_view.player, pose, Find(latest, pose.object)))
            latest[pose.object] = pose;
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
    auto* work = Find(m_objects, aObject);
    const auto plan = ReleasePose(aObject, item, m_view.player, work && work->claim, position, last);
    if (plan.send)
        LetGo(*plan.send);
    if (plan.pending && work && work->claim)
        work->claim->released = plan.pending;
}

void Inventory::LetGo(const Pose& aRest)
{
    m_session.Send(MessageFrom<RequestRelease>({m_actor, aRest}));
}

void Inventory::OnObject(const LooseItem& aItem)
{
    const auto id = aItem.object;
    auto* work = Find(m_objects, id);
    const auto update = DecideObject(m_view.player, Find(m_view.objects, id), aItem, work);
    if (!update)
        return;
    if (NewLanding(aItem, Find(m_view.objects, id)))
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
    const auto change = ObserveGrip(m_hand, now);
    if (change.sample && now)
        return Sample(now->object, *grips, aNow);
    if (change.release && m_hand)
    {
        const auto object = m_hand->object;
        m_hand.reset();
        Released(object, *grips);
    }
    if (!change.claim || !now)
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
