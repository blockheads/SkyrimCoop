#include <Messages/ObjectMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <world/HostObjects.h>
#include <world/rules/Activation.h>
#include <world/rules/NpcMove.h>
#include <world/rules/State.h>
#include <world/rules/Traps.h>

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
    if (aCompleted != ActionId{})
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
    if (const auto* player = Find(m_players, aBody.actor); player && player->first == aBody)
    {
        m_missing.erase(player->second);
        m_joining.erase(player->second);
        m_players.erase(aBody.actor);
    }
    std::erase_if(m_orders, [aBody](const ObjectOrder& aOrder) { return aOrder.use.player == aBody; });
    std::erase_if(m_picks, [aBody](const auto& aPick) { return aPick.second.grant.player == aBody; });
    m_ignoredMoves += std::erase_if(m_moves, [aBody](const auto& move) {
        return move.player == aBody || move.actor == aBody || move.target == aBody;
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
    const auto* player = Find(m_players, aOrder.use.player.actor);
    return player && player->first == aOrder.use.player && player->second == aOrder.player;
}

void HostObjects::MoveNpc(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, const ActorFacts& aActor,
                          const NpcMove& aMove)
{
    if (aSender != m_here && MayMoveNpc(aSender, aPlayer, aActor, aMove))
        m_moves.push_back(aMove);
    else
        ++m_ignoredMoves;
}

bool HostObjects::Move(WorldPort& aPort, const NpcMove& aMove, ActorLife aLocal, std::span<const ActorSource> aSources)
{
    const auto actor = std::ranges::find(aSources, aMove.actor, &ActorSource::body);
    const auto* player = Find(m_players, aMove.player.actor);
    if (actor == aSources.end() || !actor->handle || actor->playback != PlayerId{} || !player ||
        player->first != aMove.player)
        return false;
    if (aMove.marker)
    {
        const auto marker = Read(aPort, {aMove.marker});
        return marker && marker->base && !marker->state.flags.deleted && aPort.MoveNpc(*actor, marker->address, aMove);
    }
    if (aMove.target == aLocal)
        return aPort.MoveNpc(*actor, ActorSource{aLocal}, aMove);
    if (const auto* guest = Find(m_players, aMove.target.actor))
        return guest->first == aMove.target && aPort.MoveNpc(*actor, aMove.target, aMove);
    const auto target = std::ranges::find(aSources, aMove.target, &ActorSource::body);
    return target != aSources.end() && target->handle && aPort.MoveNpc(*actor, *target, aMove);
}

void HostObjects::Contact(GameLoop, PlayerId aPlayer, const ActorFacts& aActor, const TrapTouch& aTouch)
{
    if (aPlayer != m_here && AcceptTouch(aPlayer, aActor, aTouch))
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
        if (write->personal)
        {
            m_personal.insert(write->form);
            m_globals.erase(write->form);
        }
        else
            m_written.insert(write->form);
        return;
    }
    if (const auto* change = std::get_if<ObjectDirty>(&aEvent); change && (change->fields & ObjectHealth))
        m_cuts.erase(change->form);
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
    if (!here || aOrder.use.verb != ObjectVerb::Harvested || !CanPick(*here, grant, aOrder.use.player))
        return;
    // The actual player already has the produce. Never put another copy in the host's actor inventory.
    ObjectReport result{grant.id, here->base, grant.action, ObjectHarvest};
    result.state.harvested = true;
    aPort.Apply(here->address, result, {ObjectHarvest});
    aPort.HarvestEvent(here->address, grant.player);
    Capture(aPort, {grant.id.form, ObjectHarvest}, grant.action);
}

void HostObjects::Refresh(WorldPort& aPort, const ObjectOrder& aOrder, const ObjectFacts& aHere)
{
    if (m_here == aOrder.player)
        return;
    // A guest may still have a recorded edit whose flag the host cleared on returning to default.
    const auto& use = aOrder.use;
    const auto* old = Find(m_records, use.id.form);
    const auto requested = use.verb == ObjectVerb::Refresh ? use.observed : 0u;
    const auto rest = use.verb == ObjectVerb::Refresh ? use.seen : ActionId{};
    if (rest != ActionId{} && rest != m_completed)
        return;
    const auto known = rest != ActionId{} && old ? old->latest.fields : 0u;
    const auto fields = Applicable(aHere, aHere.recorded | requested | known | ObjectFlags | ObjectLocked | ObjectOpen |
                                              ObjectHarvest | ObjectHealth) &
                        ~ObjectGraph;
    Record current = old ? *old : Record{};
    const ObjectReport observed{use.id, aHere.base, current.latest.used, fields, aHere.state};
    MergeObject(current.latest, observed);
    current.address = aHere.address;
    current.latest.rest = rest;
    if (rest != ActionId{})
        current.latest.recorded = aHere.recorded;
    if (aHere.recorded & ObjectGraph)
        current.animated = true;
    Snapshot(aPort, current, aOrder.player);
}

void HostObjects::Use(WorldPort& aPort, const ObjectOrder& aOrder)
{
    const auto& use = aOrder.use;
    const auto form = use.id.form;
    const auto* pick = Find(m_picks, form);
    if (use.verb == ObjectVerb::Harvested || use.verb == ObjectVerb::Refused)
    {
        if (pick)
            Picked(aPort, aOrder, *pick);
        return;
    }
    const bool local = m_here == aOrder.player;
    if (!local && CanDeferRefresh(use, m_completed))
        return Lookup(aPort, aOrder);
    const auto here = Read(aPort, use.id);
    if (!here)
        return;
    const auto* old = Find(m_records, form);
    const auto used = old ? old->latest.used : ActionId{};
    ObjectReport result{use.id, here->base, used, 0, here->state};
    switch (DecideUse(use, *here, used, local, pick != nullptr))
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
        // A blocked activation can return false after delivering OnActivate.
        if (!pull.activated && !here->blocked && pull.clip.empty())
        {
            if (const auto current = Read(aPort, use.id))
                Refresh(aPort, aOrder, *current);
            return;
        }
        Capture(aPort, {form, ObjectOpen | ObjectHarvest | ObjectLocked}, m_out.NewAction());
        if (SendClip(pull.clip))
            Clip(aPort, {use.id, pull.clip, aOrder.player});
        return;
    }
    case UseStep::UnlockOpen:
        result.fields = ObjectOpen;
        result.state.open = true;
        [[fallthrough]];
    case UseStep::Unlock:
        result.fields |= ObjectLocked;
        result.state.lock.locked = false;
        break;
    case UseStep::Lid:
        result.fields = ObjectOpen;
        result.state.open = use.open;
        break;
    case UseStep::WaitForModel:
        result.fields = ObjectHealth;
        result.state.health = use.health;
        if (const auto* cut = Find(m_cuts, form); !cut || use.health < cut->state.health)
            m_cuts[form] = result;
        return;
    case UseStep::Damage:
        result.fields = ObjectHealth;
        result.state.health = use.health;
        break;
    }
    aPort.Apply(here->address, result, {result.fields});
    // 19526 can also change the destroyed bit. A guest with no model must see that bit now.
    const auto changed = result.fields == ObjectHealth ? ObjectHealth | ObjectFlags : result.fields;
    Capture(aPort, {form, changed});
}

void HostObjects::Lookup(WorldPort& aPort, const ObjectOrder& aOrder)
{
    if (auto* waiting = Find(m_missing, aOrder.player))
    {
        for (auto& row : *waiting)
        {
            if (!row.Matches(aOrder.use))
                continue;
            // A second attachment can expose another change the host has already cleared.
            row.request.observed |= aOrder.use.observed;
            row.due = m_frame;
            m_nextRetry = m_frame;
            row.retries = 0;
            row.cellProbe = false;
            return;
        }
    }
    const auto here = Read(aPort, aOrder.use.id);
    if (!Current(aOrder))
        return;
    if (here)
        return Refresh(aPort, aOrder, *here);

    // One guest walking through many cells cannot evict another guest's reads.
    auto& waiting = m_missing[aOrder.player];
    if (waiting.size() == kMissingPerGuest)
        waiting.pop_front();
    const auto due = NextRefreshRead(m_frame, 0);
    waiting.push_back({aOrder.use, due, 1});
    m_nextRetry = std::min(m_nextRetry, due);
}

void HostObjects::RetryRefreshes(WorldPort& aPort)
{
    if (m_missing.empty() || (m_appeared.empty() && m_loadedCells.empty() && m_nextRetry > m_frame))
        return;
    m_nextRetry = UINT64_MAX;
    constexpr size_t budget = 8;
    std::vector<std::pair<ObjectOrder, bool>> ready;
    for (auto& [player, waiting] : m_missing)
    {
        for (auto& row : waiting)
        {
            const auto form = row.request.id.form;
            if (m_appeared.contains(form) || m_loadedCells.contains(form))
            {
                row.due = m_frame;
                row.retries = 0;
                row.cellProbe = false;
            }
            else if (!m_loadedCells.empty() && ProbeOnCellLoad(row.request.observed, row.due))
            {
                // 19146 fires even when some references never get 3D. Check once next frame
                // so exact matches have this frame's budget and a miss goes back to sleep.
                row.due = m_frame + 1;
                row.cellProbe = true;
            }
            if (row.due <= m_frame && ready.size() < budget)
            {
                ready.emplace_back(ObjectOrder{player, row.request}, std::exchange(row.cellProbe, false));
                row.due = NextRefreshRead(m_frame, row.retries);
                if (row.due != UINT64_MAX)
                    ++row.retries;
            }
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
        if (std::erase_if(*waiting, [&](const MissingForm& row) { return row.Matches(order.use); }))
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
            if (record.kind == ObjectKind::Hazard)
                if (const auto here = Read(aPort, record.latest.id); !here || here->state.flags.deleted)
                    Gone(form);
        }
    for (const auto& [player, save] : m_joining)
        for (const auto& [_, record] : m_records)
            if (record.recorded == ActionId{} || record.recorded > save)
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
        if (const auto object = Read(aPort, touch.trap);
            object && object->base && !object->state.flags.deleted && !object->state.flags.disabled)
            static_cast<void>(aPort.Touch(object->address, touch));
}
} // namespace Coop
