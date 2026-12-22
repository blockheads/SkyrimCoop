#include <algorithm>
#include <core/Lookup.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Hand.h>
#include <inventory/rules/Objects.h>
#include <inventory/rules/Pickup.h>

namespace Coop
{
void Inventory::Refused(const Unavailable& aRefusal)
{
    m_view.refusal = aRefusal;
    if (aRefusal.refusedDrop)
    {
        if (auto* original = Find(m_originals, aRefusal.refusedDrop))
            original->failure = aRefusal.reason;
        return;
    }
    const auto id = aRefusal.object;
    if (m_early && RefusesEarly(*m_early, aRefusal))
        m_early.reset();
    if (auto next = AfterRefusal(Find(m_view.objects, id), Find(m_objects, id), m_hand, aRefusal))
        m_objects[id] = std::move(*next);
}

bool Inventory::Collecting(ItemId aBase) const
{
    return std::ranges::any_of(m_objects, [aBase](const auto& aRow) {
        const auto* pickup = std::get_if<CollectStack>(&aRow.second.step);
        return pickup && pickup->stack.item.base == aBase;
    });
}

void Inventory::PresentObjects()
{
    for (auto& [id, work] : m_objects)
    {
        if (work.waiting || std::holds_alternative<AwaitReference>(work.step))
            continue;
        if (!std::holds_alternative<std::monostate>(work.step))
        {
            const auto next = Present(id, work.step);
            work.waiting = next == FollowUp::Wait;
            if (next != FollowUp::Done)
                continue;
            work.step = {};
        }
        if (work.placement == Placement::Free)
        {
            auto* grips = m_port.Grips();
            if (!grips || grips->Free(id))
                work.placement = Placement::None;
            continue;
        }
        if (work.placement != Placement::Pending || work.claim)
            continue;
        auto* grips = m_port.Grips();
        const auto* item = Find(m_view.objects, id);
        // A copy plays another game's hold, and a release's last steps, before the record's rest.
        const auto* shown = Find(m_view.held, id);
        if (!shown && m_held.contains(id))
            continue; // The hold's played steps come first, a release's rest after them (PlayHeld).
        const auto result = grips && item && item->present
                                ? grips->Place(shown ? *shown : item->pose, shown || item->grip.has_value())
                                : BodyAccess::Absent;
        work.placement = AfterPlacement(result);
    }
    std::erase_if(m_objects, [](const auto& aRow) {
        const auto& work = aRow.second;
        return std::holds_alternative<std::monostate>(work.step) && !work.claim && work.placement == Placement::None;
    });
}

FollowUp Inventory::Present(SubjectId aObject, ObjectStep& aStep)
{
    if (const auto* roll = std::get_if<RollCorrection>(&aStep))
        return MatchRoll(aObject, *roll);
    if (const auto* pick = std::get_if<HostPick>(&aStep))
    {
        const auto seen = m_port.Observe(aObject);
        const auto step = DecideHostPick(aObject, pick->base, seen);
        if (step == RollStep::Match && seen.stack)
            m_port.MatchRoll(aObject, seen.stack->item.base, pick->base);
        return step == RollStep::Wait ? FollowUp::Wait : FollowUp::Done;
    }

    auto* grips = m_port.Grips();
    if ((std::holds_alternative<CollectStack>(aStep) || std::holds_alternative<RemoveReference>(aStep)) && grips &&
        !grips->Free(aObject))
        return FollowUp::Next;
    const auto seen = m_port.Observe(aObject);
    const auto* pickup = std::get_if<CollectStack>(&aStep);
    if (pickup && seen.held != aObject)
    {
        const auto result = Collect(aObject, *pickup, seen);
        if (result != FollowUp::Done)
            return result;
        // The grant retired the reference even if the original refused it. Only cleanup may run again.
        aStep = RemoveReference{};
        return FollowUp::Next;
    }

    const auto* release = std::get_if<ReleaseHand>(&aStep);
    const auto refused = release ? std::optional{release->press} : std::nullopt;
    const auto hand = seen.held == aObject && grips ? grips->Hand() : std::nullopt;
    const auto step = DecideClear(aObject, seen, hand, refused);
    switch (step)
    {
    case ClearStep::WatchGrip:
        return FollowUp::Next;
    case ClearStep::Release:
        if (grips && hand)
            grips->ReleaseGrip(*hand);
        break;
    case ClearStep::Remove:
        m_port.RemoveFromWorld(aObject);
        break;
    case ClearStep::Wait:
        return FollowUp::Wait;
    case ClearStep::Done:
        return FollowUp::Done;
    }
    if (pickup)
        return FollowUp::Next;
    const auto after = m_port.Observe(aObject);
    const auto current = after.held == aObject && grips ? grips->Hand() : std::nullopt;
    return AfterClear(step, DecideClear(aObject, after, current, refused));
}

void Inventory::WakeObjects(bool aReadersFinished, bool aCellLoaded, std::span<const SubjectId> aAppeared)
{
    if (aCellLoaded)
        for (auto& [id, work] : m_objects)
            work = AfterCellLoad(work);
    for (const auto id : aAppeared)
    {
        const auto* item = Find(m_view.objects, id);
        if (item && item->present && item->grip && item->grip->writer != m_view.player && item->pose.tick)
            m_objects[id].placement = Placement::Pending;
        auto* work = Find(m_objects, id);
        if (!work)
            continue;
        work->waiting = false;
        if (work->placement == Placement::Unloaded)
            work->placement = Placement::Pending;
        if (const auto* tap = std::get_if<AwaitReference>(&work->step))
        {
            const bool current = tap->actor == m_actor;
            work->step = {};
            if (current)
                PickUp(id);
        }
    }
    if (aReadersFinished)
        for (auto& [id, work] : m_objects)
            if (std::holds_alternative<CollectStack>(work.step))
                work.waiting = false;
}
} // namespace Coop
