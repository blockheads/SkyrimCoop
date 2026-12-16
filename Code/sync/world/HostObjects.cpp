#include <Messages/ObjectMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <world/HostObjects.h>
#include <world/rules/Activation.h>
#include <world/rules/NpcMove.h>
#include <world/rules/Refresh.h>
#include <world/rules/State.h>
#include <world/rules/Traps.h>
#include <world/rules/Variables.h>

namespace Coop
{
void HostObjects::Join(GameLoop, PlayerId aPlayer, ActorLife aBody, ActionId aSave)
{
    m_players[aBody.actor] = {aBody, aPlayer};
    if (aPlayer != m_here)
        m_joining[aPlayer] = aSave;
}

std::vector<std::pair<ObjectId, ObjectAddress>> HostObjects::Rest(GameLoop, WorldPort& aPort, ActionId aCompleted)
{
    m_completed = aCompleted;
    for (auto& [_, waiting] : m_missing)
        std::erase_if(waiting, [this](const MissingForm& row) { return !CanDeferRefresh(row.request, m_completed); });
    std::erase_if(m_missing, [](const auto& entry) { return entry.second.empty(); });
    std::vector<std::pair<ObjectId, ObjectAddress>> chests;
    if (ReadRestChests(aCompleted))
        for (const auto form : aPort.Attached(ObjectScan::Poses))
        {
            const auto id = Id(form);
            if (const auto chest = CreatedChest(id))
                chests.emplace_back(id, *chest);
        }
    return chests;
}

void HostObjects::Retire(GameLoop, ActorLife aBody)
{
    if (const auto player = RetiringReader(Find(m_players, aBody.actor), aBody))
    {
        m_missing.erase(*player);
        m_joining.erase(*player);
        m_players.erase(aBody.actor);
    }
    std::erase_if(m_orders, [aBody](const ObjectOrder& aOrder) { return aOrder.use.player == aBody; });
    std::erase_if(m_picks, [aBody](const auto& aPick) { return aPick.second.grant.player == aBody; });
    m_ignoredMoves += std::erase_if(m_moves, [aBody](const auto& move) {
        return RetireNpcMove(move, aBody);
    });
    std::erase_if(m_commands, [aBody](const auto& aEdit) { return aEdit.player == aBody; });
    std::erase_if(m_beastPoints, [aBody](const auto& aChange) { return aChange.player == aBody; });
    std::erase_if(m_contacts, [aBody](const TrapTouch& aTouch) { return aTouch.target == aBody; });
}

void HostObjects::Request(GameLoop, PlayerId aPlayer, const ActorFacts& aActor, const ObjectUse& aUse)
{
    if (MayUse(aPlayer, aActor, aUse))
        m_orders.push_back({aPlayer, aUse});
}

bool HostObjects::Current(const ObjectOrder& aOrder) const
{
    return CurrentOrder(aOrder, Find(m_players, aOrder.use.player.actor));
}

void HostObjects::MoveNpc(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, const ActorFacts& aActor,
                          const NpcMove& aMove)
{
    if (QueueNpcMove(m_here, aSender, aPlayer, aActor, aMove))
        m_moves.push_back(aMove);
    else
        ++m_ignoredMoves;
}

bool HostObjects::Move(WorldPort& aPort, const NpcMove& aMove, ActorLife aLocal, std::span<const ActorSource> aSources)
{
    auto plan = PlanNpcMove(aMove, aLocal, aSources, Find(m_players, aMove.player.actor),
                            Find(m_players, aMove.target.actor));
    if (plan.marker)
        plan.destination = LiveMarker(Read(aPort, {plan.marker}));
    return plan.destination && aPort.MoveNpc(plan.actor, *plan.destination, aMove);
}

void HostObjects::Contact(GameLoop, PlayerId aPlayer, const ActorFacts& aActor, const TrapTouch& aTouch)
{
    if (QueueTouch(m_here, aPlayer, aActor, aTouch))
        m_contacts.push_back(aTouch);
}

void HostObjects::Observe(GameLoop, ObjectEvent aEvent)
{
    if (const auto* cell = std::get_if<LoadedCell>(&aEvent))
    {
        ++m_cellLoads;
        if (!m_missing.empty())
            m_loadedCells.insert(cell->form);
        return;
    }
    if (const auto* cue = std::get_if<VisualCue>(&aEvent))
    {
        m_visuals.push_back(*cue);
        return;
    }
    if (const auto* write = std::get_if<GlobalWrite>(&aEvent))
    {
        if (RouteGlobal(*write, true, m_globals.contains(write->form)) == GlobalAction::Personal)
        {
            m_personal.insert(write->form);
            m_globals.erase(write->form);
        }
        else
            m_written.insert(write->form);
        return;
    }
    if (const auto form = CancelDamage(aEvent))
        m_cuts.erase(*form);
    m_events.push_back(std::move(aEvent));
}

void HostObjects::Appeared(GameLoop, uint32_t aForm)
{
    m_appeared.insert(aForm);
}

ObjectId HostObjects::Id(uint32_t aForm) const
{
    const auto* record = Find(m_records, aForm);
    return record ? record->latest.id : ObjectId{aForm};
}

ObjectAddress HostObjects::CreatedAddress(ObjectId aId) const
{
    const auto* record = Find(m_records, aId.form);
    return record && record->latest.id == aId ? record->address : ObjectAddress{};
}

std::optional<ObjectFacts> HostObjects::Read(WorldPort& aPort, ObjectId aId) const
{
    if (!ValidObject(aId) || Id(aId.form) != aId)
        return {};
    const auto object = aPort.Inspect(aId.form);
    if (aId.birth != ActionId{} && (!object || object->address != m_records.at(aId.form).address))
        return {};
    return object;
}

void HostObjects::Picked(WorldPort& aPort, const ObjectOrder& aOrder, const Picking& aPick)
{
    const auto grant = aPick.grant;
    if (!CompletesPick(aOrder, grant, aPick.player))
        return;
    m_picks.erase(grant.id.form);
    const auto here = Read(aPort, grant.id);
    const auto result = CompleteHarvest(aOrder.use, grant, here);
    if (!result || !here)
        return;
    aPort.Apply(here->address, *result, {ObjectHarvest});
    aPort.HarvestEvent(here->address, grant.player);
    Capture(aPort, {grant.id.form, ObjectHarvest}, grant.action);
}

void HostObjects::Refresh(WorldPort& aPort, const ObjectOrder& aOrder, const ObjectFacts& aHere)
{
    const auto current = DescribeRefresh(m_here, m_completed, aOrder, aHere, Find(m_records, aOrder.use.id.form));
    if (current)
        Snapshot(aPort, *current, aOrder.player);
}

void HostObjects::Use(WorldPort& aPort, const ObjectOrder& aOrder)
{
    const auto& use = aOrder.use;
    const auto form = use.id.form;
    const auto* pick = Find(m_picks, form);
    switch (DispatchOrder(aOrder, m_here, m_completed, pick != nullptr))
    {
    case ObjectDispatch::Reply:
        if (pick)
            Picked(aPort, aOrder, *pick);
        return;
    case ObjectDispatch::Ignore:
        return;
    case ObjectDispatch::Lookup:
        return Lookup(aPort, aOrder);
    case ObjectDispatch::Read:
        break;
    }
    const bool local = m_here == aOrder.player;
    const auto here = Read(aPort, use.id);
    const auto* old = Find(m_records, form);
    const auto used = old ? old->latest.used : ActionId{};
    const auto immediate = PlanImmediateUse(use, here, used, local, pick != nullptr);
    if (!immediate || !here)
        return;
    const auto& plan = *immediate;
    switch (plan.step)
    {
    case UseStep::Reject:
    case UseStep::Refresh:
        return Refresh(aPort, aOrder, *here);
    case UseStep::OfferPlant: {
        const HarvestGrant grant{use.id, here->base, use.player, m_out.NewAction()};
        // A reliable grant can still arrive after a long load. Only its answer or retirement releases it.
        m_picks.emplace(form, Picking{grant, aOrder.player});
        m_out.SendTo(aOrder.player, MessageFrom<NotifyHarvest>(grant));
        return;
    }
    case UseStep::Activate: {
        const auto pull = aPort.Activate(here->address, use.player, local);
        const auto outcome = FinishPull(*here, pull);
        if (outcome == PullStep::Refresh)
        {
            if (const auto current = Read(aPort, use.id))
                Refresh(aPort, aOrder, *current);
            return;
        }
        Capture(aPort, {form, plan.capture}, m_out.NewAction());
        if (outcome == PullStep::CaptureAndPlay)
            Clip(aPort, {use.id, pull.clip, aOrder.player});
        return;
    }
    case UseStep::WaitForModel:
        if (ReplaceDamage(Find(m_cuts, form), plan.edit))
            m_cuts[form] = plan.edit;
        return;
    case UseStep::Apply:
        aPort.Apply(here->address, plan.edit, {plan.edit.fields});
        Capture(aPort, {form, plan.capture});
        return;
    }
}

void HostObjects::Lookup(WorldPort& aPort, const ObjectOrder& aOrder)
{
    if (auto* waiting = Find(m_missing, aOrder.player))
    {
        for (auto& row : *waiting)
        {
            const auto merged = MergeRefresh(row, aOrder.use, m_frame);
            if (!merged)
                continue;
            row = *merged;
            m_nextRetry = row.due;
            return;
        }
    }
    const auto here = Read(aPort, aOrder.use.id);
    if (!Current(aOrder))
        return;
    if (here)
        return Refresh(aPort, aOrder, *here);

    auto& waiting = m_missing[aOrder.player];
    const auto missing = MissingRefresh(aOrder.use, m_frame, waiting.size());
    if (missing.evict)
        waiting.pop_front();
    waiting.push_back(missing.row);
    m_nextRetry = std::min(m_nextRetry, missing.row.due);
}

void HostObjects::RetryRefreshes(WorldPort& aPort)
{
    if (!ScanRefreshes(m_missing.size(), m_appeared.size(), m_loadedCells.size(), m_nextRetry, m_frame))
        return;
    m_nextRetry = UINT64_MAX;
    std::vector<std::pair<ObjectOrder, bool>> ready;
    for (auto& [player, waiting] : m_missing)
    {
        for (auto& row : waiting)
        {
            const auto form = row.request.id.form;
            const auto retry = RetryRefresh(row, m_frame, m_appeared.contains(form), m_loadedCells.contains(form),
                                            !m_loadedCells.empty(), ready.size());
            row = retry.row;
            if (retry.read)
                ready.emplace_back(ObjectOrder{player, row.request}, retry.probe);
            m_nextRetry = std::min(m_nextRetry, row.due);
        }
    }
    // Native reads can reenter Leave. Keep values across the call and find the same reader afterwards.
    for (const auto& [order, cellProbe] : ready)
    {
        if (!Current(order))
            continue;
        if (cellProbe)
            ++m_sleepingCellReads;
        const auto here = Read(aPort, order.use.id);
        auto* waiting = Find(m_missing, order.player);
        if (!here || !waiting)
            continue;
        if (std::erase_if(*waiting, [&](const MissingForm& row) { return SameRefresh(row, order.use); }))
            Refresh(aPort, order, *here);
    }
    std::erase_if(m_missing, [](const auto& entry) { return entry.second.empty(); });
}

void HostObjects::BetweenFrames(GameLoop, WorldPort& aPort, ActorLife aLocal, std::span<const ActorSource> aSources)
{
    ++m_frame;
    Variables(aPort);
    if (m_initial)
    {
        for (const auto form : aPort.Attached(ObjectScan::Poses))
            m_appeared.insert(form);
    }
    // A short-lived hazard can vanish without a final save flag. Never replay an expired cast.
    if (!m_joining.empty())
        for (auto it = m_records.begin(); it != m_records.end();)
        {
            const auto& [form, record] = *it++;
            if (CheckHazard(record.kind, !m_joining.empty()) &&
                ExpiredHazard(record.kind, Read(aPort, record.latest.id)))
                Gone(form);
        }
    for (const auto& [player, save] : m_joining)
        for (const auto& [_, record] : m_records)
            if (RequiresSnapshot(record.recorded, save))
                Snapshot(aPort, record, player);
    Flush(aPort);
    Visuals(aPort, aLocal, aSources);
    m_initial = false;
    m_joining.clear();
    // Skyrim may reenter Leave during an activation. Retire must not invalidate this batch.
    for (const auto& order : std::exchange(m_orders, {}))
        if (Current(order))
            Use(aPort, order);
    RetryRefreshes(aPort);
    m_appeared.clear();
    m_loadedCells.clear();
    for (const auto& move : std::exchange(m_moves, {}))
        if (!Move(aPort, move, aLocal, aSources))
            ++m_ignoredMoves;
    for (const auto& touch : std::exchange(m_contacts, {}))
        if (const auto object = Read(aPort, touch.trap); object && TouchLiveTrap(object))
            static_cast<void>(aPort.Touch(object->address, touch));
}
} // namespace Coop
