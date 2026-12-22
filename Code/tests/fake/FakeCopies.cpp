#include <EngineNames.h>
#include <algorithm>
#include <copy/rules/Population.h>
#include <copy/rules/Representation.h>
#include <fake/FakeCopies.h>
#include <kill_moves/PairCallbacks.h>
#include <quests/rules/Journal.h>
#include <utility>

namespace Coop::Tests
{
namespace
{
uint32_t PickedBase(const FakeCopies& aCopies, uint32_t aForm)
{
    if (const auto it = aCopies.actors.find(SubjectId{aForm}); it != aCopies.actors.end())
        return it->second.looks.base;
    if (const auto it = aCopies.placedBase.find(aForm); it != aCopies.placedBase.end())
        if (const auto base = aCopies.bases.find(it->second); base != aCopies.bases.end())
            return base->second.looks.base;
    if (const auto it = aCopies.placed.find(aForm); it != aCopies.placed.end())
        return it->second.base;
    return 0;
}
} // namespace

void FakeCopies::BeginGuest()
{
    guest = true;
    for (const auto form : localModels)
        UpdateModel(form);
}

SubjectId FakeCopies::FillConditionalScene(uint32_t aScene, SubjectId aLocalPlayer,
                                           std::span<const SubjectId> aCandidates)
{
    for (const auto id : aCandidates)
    {
        bool dead{};
        if (const auto it = actors.find(id); it != actors.end())
            dead = it->second.state.dead;
        else if (population)
            if (const auto npc = std::ranges::find(*population, static_cast<uint32_t>(id), &NpcObservation::form);
                npc != population->end() && npc->actor)
                dead = npc->actor->state.dead;
        if (dead)
            continue;
        const bool playerCopy = created.contains(id) && created.at(id) == CopyKind::Player;
        if (!AliasFillCandidate(id == aLocalPlayer, playerCopy))
            continue;
        localScene[id] = aScene;
        return id;
    }
    return {};
}

bool FakeCopies::StartModel(uint32_t aForm)
{
    const bool load = DecideActorMode(guest, aForm == 0x14, actors.contains(SubjectId{aForm})) != ActorMode::Hidden;
    queuedByte.insert(aForm);
    loading.try_emplace(aForm, QueuedLoad{load, PickedBase(*this, aForm)});
    if (!load)
    {
        m_refused.insert(aForm);
        hidden.insert(aForm);
    }
    return load;
}

void FakeCopies::FinishModel(uint32_t aForm)
{
    const auto job = loading.extract(aForm);
    if (job.empty())
        return;
    if (job.mapped().load)
    {
        queuedByte.erase(aForm);
        localModels.insert(aForm);
        modelBase[aForm] = job.mapped().base;
        hidden.erase(aForm);
        m_refused.erase(aForm);
        const auto it = actors.find(SubjectId{aForm});
        if (it != actors.end())
        {
            const auto before = it->second.key;
            Rebuild(before.body.actor);
            havokDetached.erase(before.body.actor);
            changes.push_back({before, it->second.key});
        }
    }
    m_finished.insert(aForm);
}

void FakeCopies::UpdateModel(uint32_t aForm)
{
    const auto mode = DecideActorMode(guest, aForm == 0x14, actors.contains(SubjectId{aForm}));
    if (mode == ActorMode::Hidden)
        hidden.insert(aForm);
    else if (hidden.contains(aForm) && !loading.contains(aForm))
        StartModel(aForm);
}

std::optional<NativeActor> FakeCopies::Observe(WorldId aWorld, SubjectId aId) const
{
    const auto it = actors.find(aId);
    if (it == actors.end() || it->second.key.world != aWorld)
        return {};
    auto seen = it->second;
    if (const auto bag = carried.find(aId); bag != carried.end())
        seen.carried = bag->second;
    if (racesWithoutFaceMaterial.contains(seen.looks.race))
        seen.faceMaterial = false;
    return seen;
}

NativeActor* FakeCopies::Resolve(const PlaybackActor& aActor, BuildStep aCall)
{
    calls.push_back(aCall);
    if (const auto run = std::exchange(reenter, {}))
        run();
    const auto it = actors.find(aActor.Key().body.actor);
    if (it == actors.end() || it->second.key != aActor.Key() || refuse == aCall)
        return nullptr;
    return &it->second;
}

void FakeCopies::Create(WorldId aWorld, ActorLife aBody, CopyKind aKind, const Appearance& aLooks)
{
    calls.push_back(BuildStep::Create);
    if (actors.contains(aBody.actor) || refuse == BuildStep::Create)
        return;
    created[aBody.actor] = aKind;
    const auto form = aKind == CopyKind::Placed ? static_cast<uint32_t>(aBody.actor) : nextForm++;
    if (aKind == CopyKind::Placed && unavailable.contains(form))
    {
        missing[form] = {aWorld, aBody};
        return;
    }
    if (aKind == CopyKind::Placed)
    {
        disabled.erase(form);
        questTargets.erase(form);
    }
    NativeActor actor{{aWorld, aBody, form, ++registration, 1, 1}, hasProcess};
    actor.looks.base = aLooks.base;
    if (aKind == CopyKind::Player)
        actor.looks.race = aLooks.race;
    if (aKind == CopyKind::Placed && placed.contains(form))
        actor.looks = placed.at(form);
    actor.state.dead = m_corpses.erase(aBody.actor) != 0;
    const auto base = placedBase.contains(form) ? placedBase.at(form) : aLooks.base;
    if (aKind != CopyKind::Player && bases.contains(base))
    {
        actor.npcBase = base;
        actor.looks = bases.at(base).looks;
    }
    if (aliasMessages.contains(form))
        actor.looks.name = aliasMessages.at(form);
    actors.emplace(aBody.actor, actor);
    havokDetached.erase(aBody.actor);
    if (aKind != CopyKind::Placed)
        spawned.emplace(form, actor.key.registration);
    else if (m_refused.contains(form) || loading.contains(form))
    {
        actors.at(aBody.actor).key.model = 0;
        UpdateModel(form);
    }
    else
        hidden.erase(form);
}

void FakeCopies::Remove(const ActorKey& key)
{
    // A placed reference belongs to this game. Only a spawned copy leaves the form table.
    m_waitingForSave.erase(key.registration);
    m_waitingForMenu.erase(key.registration);
    customNames.erase(key.registration);
    const auto live = spawned.find(key.form);
    if (live != spawned.end() && live->second == key.registration)
    {
        spawned.erase(live);
        m_pendingRenders = 2;
        deleted.insert(key.body.actor);
    }
}

void FakeCopies::Clear(CopyCleanup aCleanup)
{
    guest = false;
    questTargets.clear();
    hidden.clear();
    m_refused.clear();
    if (aCleanup != CopyCleanup::Leave)
    {
        loading.clear();
        queuedByte.clear();
        modelBase.clear();
        reloadAfterLoad.clear();
    }
    m_waitingForSave.clear();
    m_waitingForMenu.clear();
    customNames.clear();
    m_finished.clear();
    visible.clear();
    missing.clear();
    changes.clear();
    m_corpses.clear();
    m_outfits.clear();
    carried.clear();
    values.clear();
    changed = {};
    linked.clear();
    managers.clear();
    physics.clear();
    for (const auto& [id, actor] : actors)
    {
        if (aCleanup == CopyCleanup::Leave)
            HoldBleedout(id, actor.key.form, false, false, 0);
        if (aCleanup == CopyCleanup::AfterLoad)
            m_pending.Defer(actor.key);
        else
            Remove(actor.key);
    }
    m_heldBleedout.clear();
    if (aCleanup != CopyCleanup::Leave)
        noBleedoutRecovery.clear();
    havokDetached.clear();
    actors.clear();
}

bool FakeCopies::FinishRetirements()
{
    return m_pending.Drain(
        0,
        [this](const ActorKey& aKey) {
            Remove(aKey);
            return true;
        },
        [](const ActorKey&) {});
}

bool FakeCopies::Reveal(const PlaybackActor& aActor, const FirstFrameWait& aWait)
{
    const auto& key = aActor.Key();
    const auto it = actors.find(key.body.actor);
    if (it == actors.end() || it->second.key != key || !key.model)
        return false;
    if (!aWait.reason.empty())
    {
        warnings.emplace_back(aWait.reason);
        lateAges.push_back({aWait.lastAge, aWait.age});
    }
    if (aWait.ownerAway)
        ownerWaits.push_back(aWait.ownerAway);
    visible[key.body.actor] = key;
    return true;
}

NpcDeparture FakeCopies::Departure(const ActorSource& aSource) const
{
    const auto it = departures.find(aSource.handle);
    if (it == departures.end() || (!it->second.disabled && !aliases.contains(aSource.form)))
        return {};
    return it->second;
}

void FakeCopies::Retire(const PlaybackActor& aActor, const NpcDeparture& aDeparture)
{
    if (const auto* actor = Resolve(aActor, BuildStep::Retire))
    {
        HoldBleedout(actor->key.body.actor, actor->key.form, false, false, 0);
        if (actor->state.dead && created.contains(actor->key.body.actor) &&
            created.at(actor->key.body.actor) == CopyKind::Placed)
            m_corpses.insert(actor->key.body.actor);
        values.erase(actor->key.body.actor);
        Remove(actor->key);
        visible.erase(aActor.Key().body.actor);
        linked.erase(actor->key.body.actor);
        managers.erase(actor->key.body.actor);
        physics.erase(actor->key.body.actor);
        carried.erase(actor->key.body.actor);
        havokDetached.erase(actor->key.body.actor);
        actors.erase(aActor.Key().body.actor);
        const auto form = aActor.Key().form;
        if (form < 0xff000000)
        {
            UpdateModel(form);
            if (aDeparture.disabled)
                disabled.insert(form);
            else if (aDeparture.place && persistent.contains(form))
                questTargets[form] = *aDeparture.place;
        }
    }
}

void FakeCopies::Rebuild(SubjectId aId)
{
    auto& actor = actors.at(aId);
    visible.erase(aId);
    linked.erase(aId);
    managers.erase(aId);
    physics.erase(aId);
    ++actor.key.model;
    ++actor.key.graph;
    actor.looks.tints.clear();
    actor.hands = {};
    const auto prior = actor.state;
    actor.state = {};
    actor.state.dead = prior.dead;
    actor.state.raised = prior.raised;
}

void FakeCopies::Choose(const PlaybackActor& aActor, const NpcChoice& aChoice)
{
    auto* actor = Resolve(aActor, BuildStep::Appearance);
    if (!actor)
        return;
    if (aChoice.pick)
    {
        actor->npcBase = nextForm++;
        bases[actor->npcBase] = bases.at(aChoice.pick);
        actor->looks = bases.at(actor->npcBase).looks;
        const auto reload =
            DecideBaseReload(actor->key.model != 0, loading.contains(actor->key.form), disabled.contains(actor->key.form));
        if (reload == BaseReload::Now)
        {
            modelBase[actor->key.form] = actor->looks.base;
            Rebuild(actor->key.body.actor);
        }
        else if (reload == BaseReload::AfterLoad)
            reloadAfterLoad.insert(actor->key.form);
    }
    if (!aChoice.name.empty())
    {
        actor->looks.name = names.try_emplace(NameKey(aChoice.name), aChoice.name).first->second;
        if (!aliasMessages.contains(actor->key.form))
            customNames[actor->key.registration] = actor->looks.name;
    }
}

void FakeCopies::ClearCachedName(NativeActor& aCopy)
{
    // An alias message regenerates on read. A custom name has no second copy.
    const auto it = customNames.find(aCopy.key.registration);
    const bool written = it != customNames.end() && it->second == aCopy.looks.name;
    const bool alias = aliasMessages.contains(aCopy.key.form);
    if (NameCache{alias, alias, alias ? 1 : -2}.Keep(written))
        return;
    aCopy.looks.name = alias ? aliasMessages.at(aCopy.key.form) : "";
    changes.push_back({aCopy.key, aCopy.key});
}

void FakeCopies::SetAppearance(const PlaybackActor& aActor, const Appearance& aLooks,
                               AppearanceUpdate (*aDecide)(bool, bool))
{
    if (auto* actor = Resolve(aActor, BuildStep::Appearance))
    {
        if (saving)
        {
            m_waitingForSave.insert(actor->key.registration);
            return;
        }
        const auto update = aDecide(actor->looks.race != aLooks.race, actor->key.model != 0);
        auto tints = actor->looks.tints;
        actor->looks = aLooks;
        actor->looks.tints = std::move(tints);
        // The new base already has the race, so SwitchRace (37925) skips its 0x24 flag.
        // Update3DModel_Impl (39395) on bit 0x20 runs Set3D(0) -> DetachHavok (37307) and Actor::Load3D (37177),
        // which omits InitHavok on NPC copies; only bit 0x10 (SetScale 19665 -> InitHavok 37308) reattaches Havok.
        if (const auto flags = AppearanceEquipFlags(update); flags & 0x20)
        {
            Rebuild(aActor.Key().body.actor);
            actor->inventory.clear();
            if (flags & 0x10)
                havokDetached.erase(aActor.Key().body.actor);
            else
                havokDetached.insert(aActor.Key().body.actor);
        }
    }
}

std::optional<FurnitureReading> FakeCopies::ReadFurniture(const PlaybackActor& aActor, ObjectAddress aFurniture) const
{
    const auto& key = aActor.Key();
    const auto found = actors.find(key.body.actor);
    if (found == actors.end() || found->second.key != key || !key.graph || !key.model)
        return {};
    const auto model = furnitureModels.find(aFurniture.form);
    return FurnitureReading{.model = model == furnitureModels.end() ? 0U : model->second,
                            .controller = found->second.process ? 1U : 0U,
                            .dead = found->second.state.dead,
                            .knocked = knocked};
}

bool FakeCopies::Seat(const PlaybackActor& aActor, FurnitureWork aWork, BipedState aBiped, ObjectAddress aFurniture)
{
    const auto& key = aActor.Key();
    const auto id = key.body.actor;
    ++seatCalls;
    if (!actors.contains(id) || actors.at(id).key != key || busyBody)
        return false;
    linked.erase(id);
    managers.erase(id);
    if (aWork == FurnitureWork::Unlink)
        return true;
    if (aWork == FurnitureWork::Fall)
    {
        physics[id].graphsStep = true;
        return true;
    }
    if (aWork == FurnitureWork::Sit && key.model && key.graph && furnitureModels.contains(aFurniture.form))
    {
        linked[id] = aFurniture;
        managers[id] = furnitureModels.at(aFurniture.form);
    }
    auto& pose = physics[id];
    for (const auto step : pose.Steps(aBiped))
    {
        switch (step)
        {
        case FurnitureStep::Detach:
            pose.graphsStep = false;
            break;
        case FurnitureStep::Remove:
            pose.inWorld = false;
            pose.layer = 0;
            break;
        case FurnitureStep::Keyframe:
            pose.dynamic = false;
            break;
        case FurnitureStep::Layer:
            pose.layer = aBiped.layer;
            pose.ownGroup = true;
            break;
        case FurnitureStep::Add:
            pose.inWorld = true;
            break;
        case FurnitureStep::Attach:
            pose.graphsStep = true;
            break;
        }
    }
    return true;
}

void FakeCopies::Paint(const PlaybackActor& aActor, const std::vector<Tints::Entry>& aTints)
{
    if (auto* actor = Resolve(aActor, BuildStep::Paint); actor && actor->key.model)
        actor->looks.tints = aTints;
}

std::optional<Attributes> FakeCopies::ReadValues(const ActorSource& aSource, const AttributeMask& aMask,
                                                bool aSkipDefaults)
{
    Attributes result;
    const auto form = aSource.handle ? aSource.form : 0x14;
    if (unavailable.contains(form))
        return {};
    for (const auto& [id, value] : base[form])
        if (aMask.test(id))
        {
            reads.push_back(id);
            if (!aSkipDefaults || !defaults[form].contains(id) || value != Attribute{defaults[form].at(id)})
                result[id] = value;
        }
    return result;
}

bool FakeCopies::WriteValues(const PlaybackActor& aActor, const Attributes& aValues, const AttributeMask& aMask)
{
    const auto it = actors.find(aActor.Key().body.actor);
    if (it == actors.end() || it->second.key != aActor.Key())
        return false;
    for (const auto& [id, value] : aValues)
    {
        if (id >= aMask.size() || !aMask.test(id))
            continue;
        writes.push_back(id);
        values[it->first][id] = value;
    }
    return true;
}

void FakeCopies::FinishDeath(SubjectId aId)
{
    auto& actor = actors.at(aId);
    dying = false;
    actor.awaitingDeath = false;
    changes.push_back({actor.key, actor.key});
}

void FakeCopies::Revive(const PlaybackActor& aActor, bool aRaised)
{
    if (auto* actor = Resolve(aActor, BuildStep::Revive))
    {
        ++(aRaised ? reanimations : resurrections);
        if (!aRaised && dying)
        {
            actor->awaitingDeath = true;
            return;
        }
        actor->state.dead = false;
        actor->state.raised = aRaised;
    }
}

void FakeCopies::Dress(const PlaybackActor& aActor, const std::vector<Garment>& aItems)
{
    if (auto* actor = Resolve(aActor, BuildStep::Inventory))
    {
        const auto id = actor->key.body.actor;
        auto& bag = carried[id];
        bool mutated{};
        for (const auto& item : aItems)
            if (item.worn && item.item != ItemId{} && bag[item.item] < 1)
            {
                bag[item.item] = 1;
                ++bagAdds;
                mutated = true;
            }
        actor->inventory.clear();
        for (const auto& item : aItems)
            if (!refuseWear.contains(item.item))
                actor->inventory.push_back(item);
        if (mutated && containerEvents)
            changes.push_back({actor->key, actor->key});
        if (onWear)
            onWear(id);
    }
}

void FakeCopies::Equip(const PlaybackActor& aActor, const Hands& aHands)
{
    if (auto* actor = Resolve(aActor, BuildStep::Hands); actor && actor->process)
    {
        if (readingItems)
        {
            m_waitingForMenu.insert(actor->key.registration);
            return;
        }
        const auto id = actor->key.body.actor;
        auto& bag = carried[id];
        bool mutated{};
        const auto ensure = [&](ItemId aItem, int32_t aNeed) {
            if (aItem != ItemId{} && bag[aItem] < aNeed)
            {
                bag[aItem] = aNeed;
                ++bagAdds;
                mutated = true;
            }
        };
        if (aHands.both)
            ensure(aHands.right, 1);
        else
        {
            const int32_t need = aHands.left == aHands.right ? 2 : 1;
            ensure(aHands.left, need);
            ensure(aHands.right, need);
        }
        actor->hands = aHands;
        if (mutated && containerEvents)
            changes.push_back({actor->key, actor->key});
        if (onWear)
            onWear(id);
    }
}

void FakeCopies::Trim(const PlaybackActor& aActor, std::span<const CopyDrop> aDrops)
{
    if (auto* actor = Resolve(aActor, BuildStep::Trim))
    {
        if (readingItems)
        {
            m_waitingForMenu.insert(actor->key.registration);
            return;
        }
        const auto id = actor->key.body.actor;
        auto& bag = carried[id];
        bool mutated{};
        for (const auto& drop : aDrops)
        {
            bag[drop.item] -= drop.count;
            if (bag[drop.item] <= 0)
                bag.erase(drop.item);
            ++bagRemoves;
            mutated = true;
        }
        if (mutated && containerEvents)
            changes.push_back({actor->key, actor->key});
    }
}

namespace
{
void Write(ActorPool& aPool, const PoolWrite& aWrite)
{
    // As in FakeActorState, damage cannot heal above the modified maximum.
    switch (aWrite.part)
    {
    case PoolPart::Permanent:
        aPool.current += aWrite.value - aPool.permanent;
        aPool.permanent = aWrite.value;
        break;
    case PoolPart::Temporary:
        aPool.current += aWrite.value - aPool.temporary;
        aPool.temporary = aWrite.value;
        break;
    case PoolPart::Current:
        aPool.current = std::min(aWrite.value, aPool.permanent + aPool.temporary);
        break;
    }
}
} // namespace

std::set<uint32_t> FakeCopies::ChangedFactions()
{
    return std::exchange(factionChanges, {});
}

std::optional<std::vector<FactionRank>> FakeCopies::ReadFactions(const ActorSource& aSource)
{
    ++factionReads;
    return factions[aSource.handle ? aSource.form : 0x14u];
}

std::optional<std::vector<FactionRank>> FakeCopies::ReadFactions(const PlaybackActor& aActor)
{
    ++factionReads;
    const auto it = actors.find(aActor.Key().body.actor);
    if (it == actors.end() || it->second.key != aActor.Key())
        return {};
    return factions[it->second.key.form];
}

bool FakeCopies::SetFactions(const PlaybackActor& aActor, std::span<const FactionRank> aRanks)
{
    const auto it = actors.find(aActor.Key().body.actor);
    if (it == actors.end() || it->second.key != aActor.Key())
        return false;
    auto& rows = factions[it->second.key.form];
    for (const auto& change : aRanks)
    {
        auto where = std::ranges::lower_bound(rows, change.faction, {}, &FactionRank::faction);
        if (where != rows.end() && where->faction == change.faction)
            where = rows.erase(where);
        if (change.rank >= 0)
            rows.insert(where, change);
    }
    return true;
}

void FakeCopies::HoldBleedout(SubjectId aId, uint32_t aForm, bool aCopy, bool aDead, uint8_t aDown)
{
    const auto next =
        DecideBleedoutHold(aCopy, aDead, aDown, noBleedoutRecovery.contains(aForm), m_heldBleedout.contains(aId));
    if (next.action == BleedoutAction::Set)
        noBleedoutRecovery.insert(aForm);
    else if (next.action == BleedoutAction::Clear)
        noBleedoutRecovery.erase(aForm);
    if (next.holding)
        m_heldBleedout.insert(aId);
    else
        m_heldBleedout.erase(aId);
}

void FakeCopies::UpdateActors()
{
    for (auto& [id, actor] : actors)
    {
        if (actor.process && actor.state.sneaking && !PairCallbacks::Refuses(created.contains(id), 0x13007))
            actor.state.sneaking = false;
        // Character::UpdateMagicAndRegen (38785) -> Actor::sub_38632: clears life state 8 at once when
        // bleedoutTimer is 0 (38631 never runs on copies) unless kNoBleedoutRecovery (flags2 & 0x20) is set.
        if (actor.process && actor.state.down == 8 && !noBleedoutRecovery.contains(actor.key.form))
            actor.state.down = 0;
    }
}

void FakeCopies::Restore(const PlaybackActor& aActor, const ActorCondition& aState,
                         std::span<const PoolWrite> aWrites, std::optional<bool> aDraw)
{
    auto* actor = Resolve(aActor, BuildStep::State);
    if (!actor || !actor->process)
        return;
    if (actor->state.dead)
    {
        HoldBleedout(actor->key.body.actor, actor->key.form, true, true, 0);
        if (!aState.dead)
            return;
    }
    auto next = aState;
    if (hasDeathPort)
    {
        next.dead = actor->state.dead;
        next.raised = actor->state.raised;
    }
    next.drawn = actor->state.drawn;
    if (aDraw)
    {
        ++draws;
        if (!refuseDraw)
        {
            next.drawn = *aDraw;
            actor->weaponChanging = false;
        }
    }
    next.health = actor->state.health;
    next.magicka = actor->state.magicka;
    next.stamina = actor->state.stamina;
    for (const auto& write : aWrites)
    {
        valueWrites.push_back(write);
        switch (write.pool)
        {
        case Vital::Health: {
            const float before = next.health.current;
            Write(next.health, write);
            // Actor::sub_38492 -> Actor::sub_38633: a positive health delta with bleedoutThreshold 0
            // clears life state 8 unless kNoBleedoutRecovery (flags2 & 0x20) is set.
            if (actor->state.down == 8 && next.health.current > before &&
                !noBleedoutRecovery.contains(actor->key.form))
                actor->state.down = 0;
            break;
        }
        case Vital::Magicka:
            Write(next.magicka, write);
            break;
        case Vital::Stamina:
            Write(next.stamina, write);
            break;
        }
    }
    HoldBleedout(actor->key.body.actor, actor->key.form, true, next.dead, next.down);
    actor->state = next;
}
} // namespace Coop::Tests
