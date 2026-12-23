#include <Messages/CopyMessages.h>
#include <Messages/PlaybackMessages.h>
#include <algorithm>
#include <copy/Copies.h>
#include <copy/rules/Attributes.h>
#include <copy/rules/Representation.h>
#include <core/Lookup.h>
#include <core/Session.h>
#include <core/rules/Object.h>
#include <utility>

namespace Coop
{
Copies::Copies(Session& aSession, PlayerId aHost, ActorLife aLocal, CopyPort* apPort)
    : m_session(aSession), m_pPort(apPort), m_view{aSession.World(), aSession.Local(), aHost, aLocal},
      m_sources{{aLocal}}
{
}

void Copies::Report(const ActorReport& aReport)
{
    m_session.Send(MessageFrom<RequestActorReport>(aReport));
}

void Copies::RetireNpc(ActorLife aBody, const NpcDeparture& aDeparture)
{
    m_session.Send(MessageFrom<RequestRetireActor>({aBody, aDeparture}));
}

void Copies::Changed(const RegistrationChange& aChange)
{
    m_changes.push_back(aChange);
}

void Copies::Publish(GameLoop)
{
    if (std::exchange(m_dirty, false))
        m_published.store(std::make_shared<const CopyView>(m_view));
}

void Copies::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* point = MessageAs<NotifyGraphPoint>(aNotice))
        m_poses[point->next.stream.body.actor] = {point->next.stream, point->tick};
    // On a late join the live stream may arrive while the host is requesting a fresh point.
    if (const auto* run = MessageAs<NotifyGraphRun>(aNotice))
    {
        const auto stream = run->first.stream;
        auto& pose = m_poses[stream.body.actor];
        if (pose.stream != stream)
            pose = {stream};
        if (!pose.due)
            for (auto it = run->inputs.rbegin(); it != run->inputs.rend(); ++it)
                if (it->kind == GraphOperation::Update)
                {
                    pose.tick = it->tick;
                    break;
                }
    }
    if (const auto* gap = MessageAs<NotifyGraphGap>(aNotice))
        m_poses[gap->body.actor] = {*gap, 0};
    if (const auto* end = MessageAs<NotifyGraphEnd>(aNotice))
        if (const auto* pose = Find(m_poses, end->body.actor); pose && pose->stream == *end)
            m_poses.erase(end->body.actor);
    if (const auto* body = MessageAs<NotifyPlayerLife>(aNotice))
    {
        if (m_view.here != m_view.host && m_population == Population::Waiting)
            m_population = Population::Adopting;
        m_view.local = *body;
        m_sources.front().body = *body;
        m_dirty = true;
    }
    if (const auto* record = MessageAs<NotifyActorRecord>(aNotice))
    {
        const auto id = record->actor.body.actor;
        auto& row = m_view.actors[id];
        if (record->owner == m_view.here && !MatchesLife(&row, record->actor.body))
            m_reads[id] = {SharedValues(record->player), !record->player};
        if (row.record.actor.state.package != record->actor.state.package)
            row.askedPackage = false;
        row.ready = CanKeepShowing(row, *record);
        row.record = *record;
        if (PresentHere(m_view.here, *record))
            m_pending[id].reset();
        m_dirty = true;
    }
    if (const auto* change = MessageAs<NotifyAttributes>(aNotice))
    {
        const auto* row = Find(m_view.actors, change->body.actor);
        if (MatchesLife(row, change->body) && PresentHere(m_view.here, row->record))
        {
            auto& copy = m_values[change->body.actor];
            MergeValues(copy.all, change->values);
            for (const auto& [id, value] : change->values)
                if (id < kAttributeCount)
                    copy.pending.set(id);
        }
    }
    if (const auto* membership = MessageAs<NotifyActorFactions>(aNotice))
    {
        const auto id = membership->body.actor;
        const auto* row = Find(m_view.actors, id);
        if (MatchesLife(row, membership->body) && PresentHere(m_view.here, row->record))
            m_factions[id] = {membership->ranks, {}};
    }
    if (const auto* body = MessageAs<NotifyRetireActor>(aNotice))
    {
        const auto* row = Find(m_view.actors, body->actor);
        if (!MatchesLife(row, *body))
            return;
        m_view.retired.emplace(body->actor, body->life);
        if (PresentHere(m_view.here, row->record))
            m_retiring.push_back({*body, row->binding, body->departure});
        m_view.actors.erase(body->actor);
        m_pending.erase(body->actor);
        m_unseen.erase(body->actor);
        m_retries.erase(body->actor);
        m_poses.erase(body->actor);
        m_values.erase(body->actor);
        m_reads.erase(body->actor);
        m_factions.erase(body->actor);
        m_sentFactions.erase(body->actor);
        m_seated.erase(body->actor);
        m_dirty = true;
    }
}

namespace
{
void CountPackageChange(CopyView& aView, const ActorReport& aBefore, const ActorReport& aAfter)
{
    if (aBefore.body != aAfter.body || aBefore.state.package == aAfter.state.package)
        return;
    ++aView.packageChanges;
    auto state = aBefore.state;
    state.package = aAfter.state.package;
    if (state == aAfter.state && aBefore.looks == aAfter.looks && aBefore.inventory == aAfter.inventory &&
        aBefore.hands == aAfter.hands)
        ++aView.packageOnly;
}

void IdentifyFurniture(ActorCondition& aState, const Copies::SeatId& aId)
{
    if (aState.furniture.form)
    {
        const auto id = aId(aState.furniture.form);
        aState.furniture = ValidObject(id) ? id : ObjectId{};
    }
}
} // namespace

void Copies::Capture(GameLoop, uint64_t aNow, const Looks& aLooks, const SeatId& aId)
{
    if (!m_pPort)
        return;
    for (const auto& change : m_pPort->Changes())
        Changed(change);
    // A kill is read at once: the ragdoll flies from then on, and its body is claimed against this report. The read
    // also has what the corpse dropped and gained.
    if (!m_pPort->Deaths().empty())
        m_nextRead = 0;
    if (!m_session.AcceptingInput() || aNow < m_nextRead)
        return;
    m_nextRead = aNow + 100;
    if (m_view.here == m_view.host)
        Discover(aLooks, aId);
    auto player = m_pPort->ReadPlayer();
    if (!player)
        return;
    ++m_playerReads;
    player->body = m_view.local;
    IdentifyFurniture(player->state, aId);
    if (const auto* look = Find(aLooks, player->body.actor); look && look->body == player->body)
        player->state.gaze = look->gaze;
    if (player != m_report)
    {
        if (m_report)
            CountPackageChange(m_view, *m_report, *player);
        m_report = std::move(player);
        Report(*m_report);
    }
}

bool Copies::ToldDeath(GameLoop, ActorLife aBody) const
{
    const auto* resident = Find(m_residents, aBody.actor);
    return resident && resident->source.body == aBody && resident->report.state.dead;
}

void Copies::Furniture(GameLoop, const std::function<ObjectAddress(ObjectId)>& aResolve)
{
    if (!m_pPort || !m_session.AcceptingInput())
        return;
    for (const auto& [id, row] : m_view.actors)
    {
        const auto& state = row.record.actor.state;
        const bool seated = state.seated && !state.dead;
        if (!row.binding || row.binding->body != row.record.actor.body || (!seated && !m_seated.contains(id)))
            continue;
        const PlaybackActor actor(*row.binding);
        const auto address = seated && ValidObject(state.furniture) ? aResolve(state.furniture) : ObjectAddress{};
        const auto seen = m_pPort->ReadFurniture(actor, address);
        if (!seen)
            continue;
        const auto work = DecideFurniture(seated, *seen);
        const AppliedSeat target{*row.binding,     address, seen->model,
                                 seen->controller, work,    state.dead ? BipedState{} : state.biped};
        auto& applied = m_seated[id];
        if (applied != target)
        {
            // A partial change can still need undoing if the owner stands now.
            applied = {};
            if (!m_pPort->Seat(actor, work, target.biped, address))
                continue;
            applied = target;
        }
        // A living worker can still get up after a knockdown.
        if (work == FurnitureWork::Stand || (work == FurnitureWork::Fall && state.dead && seen->dead))
            m_seated.erase(id);
    }
}

void Copies::Discover(const Looks& aLooks, const SeatId& aId)
{
    auto seen = m_pPort->ReadNpcs();
    if (!seen)
        return;
    if (m_population == Population::Waiting)
    {
        // A restored actor can be announced before the first native scan. Bind its existing life.
        for (const auto& [id, row] : m_view.actors)
            if (!row.record.player)
                m_residents.emplace(id, Resident{{row.record.actor.body}, row.record.actor});
        m_population = Population::Active;
    }
    for (auto& npc : *seen)
    {
        if (npc.actor)
            IdentifyFurniture(npc.actor->state, aId);
        const auto id = NpcSubject(npc.form);
        const auto* look = Find(aLooks, id);
        const auto* resident = Find(m_residents, id);
        if (npc.actor && look && resident && resident->source.body == look->body &&
            resident->source.handle == npc.handle && !resident->report.state.dead)
            npc.actor->state.gaze = look->gaze;
    }
    auto census = ComparePopulation(m_view, m_residents, *seen);
    for (const auto& body : census.retired)
    {
        const auto& source = m_residents.at(body.actor).source;
        const bool read = ReadDeparture(source, census.present.contains(body.actor));
        RetireNpc(body, read ? m_pPort->Departure(source) : NpcDeparture{});
    }
    for (const auto& report : census.changed)
    {
        if (const auto* previous = Find(m_residents, report.body.actor))
            CountPackageChange(m_view, previous->report, report);
        Report(report);
    }
    m_residents = std::move(census.present);
    m_sources.resize(1);
    m_teammates.clear();
    for (const auto& [id, npc] : m_residents)
    {
        m_sources.push_back(npc.source);
        if (npc.teammate && !npc.report.state.dead)
            m_teammates.push_back(npc.source);
    }
}

void Copies::Update(GameLoop, uint64_t aNow)
{
    m_now = aNow;
    for (const auto& result : std::exchange(m_results, {}))
    {
        if (result.attempted == BuildStep::Retire && result.after && RemovalBlocked(result.body, result.after))
        {
            m_blockedRemoval[result.body.actor] = result.after->key;
            continue;
        }
        auto* row = Find(m_view.actors, result.body.actor);
        if (!MatchesLife(row, result.body))
            continue;
        const auto next = DecideBuild(m_view.world, result.body, &row->record.actor, row->binding, result.after,
                                      StartingNpc(*row), KindOf(row->record));
        if (next == BuildStep::Stale)
        {
            m_retries.erase(result.body.actor);
            continue;
        }
        // Try the local record first. A refused package readback gets one new ordered reply,
        // even when the owner's observations have not changed since its original report.
        if (result.after && result.after->state.package == row->record.actor.state.package)
            row->askedPackage = false;
        else if (result.attempted == BuildStep::State && result.after && m_session.AcceptingInput() &&
                 NeedsPackageRefresh(*row, *result.after))
        {
            row->askedPackage = true;
            m_session.Send(MessageFrom<RequestNpcRefresh>(result.body));
        }
        // Real clothing or hands can apply enchantments after the owner's value arrived.
        if (EquipmentInstalled(result.attempted, next))
        {
            if (row->record.player)
                ++row->skillRevision;
            if (auto* copy = Find(m_values, result.body.actor))
                copy->installed.reset();
        }
        const auto binding = result.after ? std::optional{result.after->key} : std::nullopt;
        const bool ready = CanRender(next);
        if (ready && binding)
            row->installed = binding->registration;
        if (row->binding != binding || row->ready != ready)
        {
            if (binding && binding->model && (!row->binding || !binding->SameModel(*row->binding)))
                RestartFirstFrame(m_unseen[result.body.actor], aNow);
            row->binding = binding;
            row->ready = ready;
            m_dirty = true;
        }
        const auto id = result.body.actor;
        if (const auto retry = RetryBuild(result.attempted, next, row->record, result.after, Find(m_retries, id), aNow))
            m_retries[id] = *retry;
        else
            m_retries.erase(id);
        const auto work = AfterBuild(result.attempted, next, result.before, binding);
        if (work == BuildWork::Apply)
            m_pending[result.body.actor].reset();
        else if (work == BuildWork::Observe)
            m_pending.try_emplace(result.body.actor, next);
    }
    for (const auto& [id, retry] : m_retries)
        if (aNow >= retry.due)
            m_pending[id].reset();
    for (const auto& change : m_changes)
    {
        const auto& key = change.previous;
        if (const auto* blocked = Find(m_blockedRemoval, key.body.actor); blocked && *blocked == key)
        {
            m_retiring.push_back({key.body, key, {}});
            m_blockedRemoval.erase(key.body.actor);
            if (m_view.actors.contains(key.body.actor))
                m_pending[key.body.actor].reset();
            continue;
        }
        auto* row = Find(m_view.actors, key.body.actor);
        if (AcceptChange(m_view.world, row, change) && PresentHere(m_view.here, row->record))
        {
            // An empty replacement from the native registry confirms loss of its handle.
            if (row->binding != change.replacement)
            {
                m_retries.erase(key.body.actor);
                if (change.replacement && change.replacement->model &&
                    (!row->binding || !change.replacement->SameModel(*row->binding)))
                    RestartFirstFrame(m_unseen[key.body.actor], aNow);
                row->askedPackage = false;
                row->binding = change.replacement;
                row->ready = false;
                m_dirty = true;
            }
            m_pending[key.body.actor].reset();
        }
    }
    m_changes.clear();
}

void Copies::BetweenFrames(GameLoop, std::span<const ActorLife> aRetained, std::span<const ActorLife> aPaired,
                           std::span<const ActorLife> aCasters,
                           const std::function<bool(const ActorLife&)>& aElsewhere)
{
    if (!m_pPort)
        return;
    for (const auto& [body, binding, departure] : std::exchange(m_retiring, {}))
    {
        if (std::ranges::find(aRetained, body) != aRetained.end() ||
            std::ranges::find(aPaired, body) != aPaired.end() ||
            std::ranges::find(aCasters, body) != aCasters.end())
            m_retiring.push_back({body, binding, departure});
        else
            Apply(body, nullptr, binding, departure);
    }
    for (const auto& [id, checking] : std::exchange(m_pending, {}))
    {
        const auto& row = m_view.actors.at(id);
        const auto& body = row.record.actor.body;
        if (std::ranges::find(aPaired, body) != aPaired.end() ||
            BuildsLater(KindOf(row.record), row.binding.has_value(), aElsewhere(body)))
            m_pending.emplace(id, checking);
        else if (checking)
            m_results.push_back({body, *checking, m_pPort->Observe(m_view.world, id), row.binding});
        else
            Apply(body, &row.record.actor, row.binding);
    }
    if (m_session.AcceptingInput())
    {
        ReadValues();
        ShowValues(aPaired);
        SyncFactions(aPaired);
    }
    if (m_population == Population::Adopting && m_session.AcceptingInput())
    {
        // Register the host's placed references before hiding the guest's unannounced actors.
        m_pPort->BeginGuest();
        m_population = Population::Active;
    }
}

void Copies::Reveal(GameLoop, uint64_t aNow, std::span<const GraphTime> aPlayed,
                    const std::function<bool(const ActorKey&)>& aPositioned,
                    const std::function<bool(const ActorLife&)>& aElsewhere)
{
    // A model ready for its graph may still need its first state write. Re-read once
    // the other prerequisites hold, including changes made during this frame's writes.
    m_oldest = 0;
    std::erase_if(m_unseen, [&](auto& aWait) {
        auto& [id, clock] = aWait;
        const auto* row = Find(m_view.actors, id);
        if (!row || !row->binding || !row->binding->model)
            return true;
        const auto& key = *row->binding;
        // A corpse already present in the loaded save can have no walking stream at all.
        const bool placedBody = row->record.actor.state.dead && KindOf(row->record) == CopyKind::Placed;
        const bool landed = placedBody || aPositioned(key);
        // Whoever stands in a place this game has not loaded attacks nobody here.
        if (!landed && aElsewhere(key.body))
            RestartFirstFrame(clock, aNow);
        const auto elapsed = aNow - std::min(aNow, clock.since);
        const auto last = clock.checked;
        clock = RunFirstFrame(clock, aNow);
        std::optional<uint64_t> point;
        std::optional<uint64_t> through;
        if (auto* pose = Find(m_poses, id); pose && pose->stream.body == key.body && !row->record.actor.state.dead)
        {
            // Wait through the updates received during installation. Freeze that cutoff
            // on the first completed job so a continuously walking actor can catch it.
            const auto* played = PlayedBy(key, aPlayed);
            if (played)
                through = played->tick;
            if (played && !pose->due)
                pose->due = played->due;
            // Playback runs behind what is received. A copy level with it plays as every visible one does.
            point = ShowFrom(pose->tick, pose->due.value_or(pose->tick), played && played->level);
        }
        const bool built = row->ready && !m_pending.contains(id);
        const bool posed = ReadyToShow(key, landed, point, through);
        bool dressed{};
        if (built && posed)
        {
            const auto seen = m_pPort->Observe(m_view.world, id);
            const auto& target = row->record.actor;
            const auto next =
                DecideBuild(m_view.world, key.body, &target, row->binding, seen, false, KindOf(row->record));
            dressed = seen && seen->key == key && DressedForDisplay(next, seen->state, target.state);
        }
        const auto reason = WaitingFor(built, landed, posed, dressed);
        const auto hidden = HoldFirstFrame(reason, clock.running) ? std::nullopt
                                                                  : m_pPort->Reveal(PlaybackActor(key), reason);
        if (!hidden)
        {
            m_oldest = std::max(m_oldest, elapsed);
            return false;
        }
        if (!reason.empty())
            m_late.push_back({key, KindOf(row->record), reason, elapsed, last - std::min(last, clock.since), *hidden});
        return true;
    });
}

void Copies::Apply(ActorLife aBody, const ActorReport* apTarget, const std::optional<ActorKey>& aBinding,
                   const NpcDeparture& aDeparture)
{
    auto seen = m_pPort->Observe(m_view.world, aBody.actor);
    const auto* row = apTarget ? Find(m_view.actors, aBody.actor) : nullptr;
    const auto kind = row ? KindOf(row->record) : CopyKind::Player;
    const auto step = DecideBuild(m_view.world, aBody, apTarget, aBinding, seen, row && StartingNpc(*row), kind);
    if (step == BuildStep::Create && apTarget)
        m_pPort->Create(m_view.world, aBody, KindOf(m_view.actors.at(aBody.actor).record), apTarget->looks);
    else if (step == BuildStep::Retire && seen)
        m_pPort->Retire(PlaybackActor(seen->key), aDeparture);
    else if (seen && apTarget)
    {
        const PlaybackActor actor(seen->key);
        switch (step)
        {
        case BuildStep::Appearance:
            // Replacing the base can clear ranks without changing the registration or model.
            if (auto* membership = Find(m_factions, aBody.actor))
                membership->installed.reset();
            if (seen->npcBase)
                m_pPort->Choose(actor, ChooseNpc(*seen, apTarget->looks));
            else
                m_pPort->SetAppearance(actor, apTarget->looks);
            break;
        case BuildStep::Paint:
            m_pPort->Paint(actor, apTarget->looks.tints);
            break;
        case BuildStep::Revive:
            m_pPort->Revive(actor, apTarget->state.raised);
            break;
        case BuildStep::Inventory:
            m_pPort->Dress(actor, apTarget->inventory);
            break;
        case BuildStep::Hands:
            m_pPort->Equip(actor, apTarget->hands);
            break;
        case BuildStep::State: {
            const auto* retry = Find(m_retries, aBody.actor);
            const auto* due = retry && retry->step == BuildStep::State ? &retry->due : nullptr;
            const auto draw = CorrectDraw(*seen, apTarget->state, due, m_now);
            if (due && draw)
                ++m_drawCorrections;
            m_pPort->Restore(actor, apTarget->state, ReconcilePools(seen->state, apTarget->state), draw);
            break;
        }
        case BuildStep::Trim:
            m_pPort->Trim(actor, ExcessCopyItems(kind, seen->carried, seen->inventory, seen->hands,
                                                 apTarget->inventory, apTarget->hands));
            break;
        case BuildStep::Create:
        case BuildStep::Retire:
        case BuildStep::Ready:
        case BuildStep::Wait:
        case BuildStep::Stale:
        case BuildStep::Gone:
            m_results.push_back({aBody, step, std::move(seen)});
            return;
        }
    }
    const std::optional<ActorKey> before = seen ? std::optional{seen->key} : std::nullopt;
    m_results.push_back({aBody, step, m_pPort->Observe(m_view.world, aBody.actor), before});
}
} // namespace Coop
