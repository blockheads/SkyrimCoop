#include <algorithm>
#include <core/Lookup.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Objects.h>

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
        const auto* item = Find(m_view.objects, id);
        auto* grips = m_port.Grips();
        const auto step = NextPlacement(work, item, grips != nullptr);
        if (step == PlacementStep::Skip)
            continue;
        if (step == PlacementStep::Free)
        {
            if (!grips || grips->Free(id))
                work.placement = Placement::None;
            continue;
        }
        const auto result = step == PlacementStep::Place && grips && item
                                ? grips->Place(item->pose, item->grip.has_value())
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

    auto* grips = m_port.Grips();
    if (FreeBeforeUse(aStep) && grips && !grips->Free(aObject))
        return FollowUp::Next;
    const auto seen = m_port.Observe(aObject);
    const auto* pickup = std::get_if<CollectStack>(&aStep);
    if (pickup && CollectNow(aStep, aObject, seen))
    {
        const auto result = Collect(aObject, pickup->stack, seen);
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

void Inventory::WakeObjects(bool aReadersFinished, std::span<const SubjectId> aAppeared)
{
    for (const auto id : aAppeared)
    {
        const auto* item = Find(m_view.objects, id);
        const auto plan = WakeObject(item, Find(m_objects, id), m_view.player, m_actor);
        if (plan.place)
            m_objects[id].placement = Placement::Pending;
        if (auto* work = Find(m_objects, id))
        {
            work->waiting = false;
            if (plan.clearTap)
                work->step = {};
        }
        if (plan.retryTap)
            PickUp(id);
    }
    if (aReadersFinished)
        for (auto& [id, work] : m_objects)
            if (ResumeCollection(work))
                work.waiting = false;
}
} // namespace Coop
