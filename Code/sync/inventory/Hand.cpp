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
    for (const auto& pose : OrderPoses(m_moved.Drain()))
        if (AcceptPose(Find(m_view.objects, pose.object), m_view.player, pose))
            m_session.SendPose(MessageFrom<RequestPose>(pose));
}

void Inventory::SendEarly(const LooseItem& aGranted)
{
    const auto early = std::exchange(m_early, {});
    if (!early)
        return;
    const auto poses = GrantEarly(*early, aGranted);
    for (const auto& pose : poses)
        Moved(m_view.world, pose);
    if (!poses.empty())
    {
        m_sample = poses.back();
        m_sentAt = poses.back().tick;
    }
}

void Inventory::PlayHeld(GameLoop, uint64_t aNow)
{
    // At most about a second of a hold's poses waits to play. Older ones go first.
    constexpr size_t kHeldPoints = 64;
    for (auto it = m_held.begin(); it != m_held.end();)
    {
        auto& [id, play] = *it;
        const auto* item = Find(m_view.objects, id);
        const auto end = item ? EndHeld(play, *item) : HeldEnd::Drop;
        for (const auto& pose : std::exchange(play.arrived, {}))
            // Mapped onto the writer's clock only: an early pose is late by design and must not slow its other copies.
            play.points.push_back({pose, m_clock.Observe(id, play.grip.writer, {pose.tick}, aNow, false).value});
        if (end == HeldEnd::Rest && !play.released)
        {
            // The reliable rest follows the last pose the hand sent.
            play.released = true;
            play.releasedAt = aNow;
            const auto at = m_clock.Observe(id, play.grip.writer, {item->pose.tick}, aNow, false).value;
            for (const auto& point : RestPoints(play.points.back(), item->pose, at))
                play.points.push_back(point);
        }
        if (play.points.size() > kHeldPoints)
            play.points.erase(play.points.begin(),
                              play.points.end() - static_cast<std::ptrdiff_t>(kHeldPoints));
        const auto show = end == HeldEnd::Drop ? HeldShow{} : ShowHeld(play.points, m_clock.Tick());
        play.points.erase(play.points.begin(), play.points.begin() + static_cast<std::ptrdiff_t>(show.played));
        const bool done = end == HeldEnd::Drop || TailDone(play, show.pose.has_value(), aNow);
        if (done)
        {
            // The record's own pose takes over: a release's rest, placed once as a free body, even when a hitch
            // played the whole hold before any of it was shown (OnObject left the placement to this).
            const bool shown = m_view.held.erase(id) > 0;
            if (item && item->present && (shown || play.released))
                m_objects[id].placement = Placement::Pending;
            m_dirty = true;
            it = m_held.erase(it);
            continue;
        }
        if (const auto* shown = Find(m_view.held, id); show.pose && (!shown || !SamePlace(*shown, *show.pose)))
        {
            m_view.held[id] = *show.pose;
            m_objects[id].placement = Placement::Pending;
            m_dirty = true;
        }
        ++it;
    }
}

void Inventory::Sample(SubjectId aObject, GripPort& aPort, uint64_t aNow)
{
    const auto* item = Find(m_view.objects, aObject);
    const auto position = aPort.Position(aObject);
    if (!position)
        return;
    const auto before = std::exchange(m_handFrame, aNow);
    const bool granted = item && item->grip && item->grip->writer == m_view.player;
    if (granted)
        m_early.reset(); // Sent with the grant (SendEarly), or of another claim.
    else if (m_early && m_early->object == aObject)
    {
        // The grant has not come yet. Keep the hand's motion for it, timed by this frame.
        if (KeepEarly(*m_early, *position, aNow))
        {
            if (const auto still = StillUntil(m_early->poses, *position, before))
                m_early->poses.push_back(*still);
            auto early = *position;
            early.tick = aNow;
            m_early->poses.push_back(early);
        }
        return;
    }
    if (auto next = NextSample(item, m_view.player, *position, m_sample, aNow - std::min(aNow, m_sentAt), aNow))
    {
        if (m_sample)
            if (const auto still = StillUntil(std::span(&*m_sample, 1), *next, before); still && still->tick < next->tick)
                Moved(m_view.world, *still);
        m_sentAt = aNow;
        m_sample = *next;
        Moved(m_view.world, *next);
    }
}

void Inventory::Released(SubjectId aObject, GripPort& aPort, uint64_t aNow)
{
    // The reliable release carries the rest. Poses of a hand never granted stay here.
    m_early.reset();
    const auto* item = Find(m_view.objects, aObject);
    const auto last = std::exchange(m_sample, {});
    const auto position = aPort.Position(aObject);
    if (item && item->grip && item->grip->writer == m_view.player)
    {
        // The last sample may still be in flight or lost. Carry it on the reliable release.
        // Timed by this frame like every held pose: a copy shows the release when its clock gets there.
        const auto rest = position ? NextSample(item, m_view.player, *position, last, 0, aNow) : std::nullopt;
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
        if (!aItem.present)
            m_objects.erase(id);
        return;
    case ObjectAction::Remove:
        m_objects[id] = {RemoveReference{}};
        return;
    case ObjectAction::Place:
        // A hold still playing places its own steps, then the rest once (PlayHeld).
        if (!m_held.contains(id))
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
        else if (m_early && m_early->object == id && work && work->claim && work->claim->number == m_early->claim)
            SendEarly(aItem);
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
        Released(old->object, *grips, aNow);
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
        m_early = EarlyHold{now->object, m_number};
        Sample(now->object, *grips, aNow);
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
