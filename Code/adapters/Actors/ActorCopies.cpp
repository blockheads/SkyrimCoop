#include <AI/AIProcess.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESRace.h>
#include <Functions/Actor.h>
#include <Functions/References.h>
#include <Memory.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <SaveLoad.h>
#include <ScopedSet.h>
#include <TES.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Appearance.h>
#include <adapters/Actors/FacePaint.h>
#include <adapters/Actors/Outfit.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Creation.h>
#include <adapters/World/Loaded.h>
#include <algorithm>
#include <chrono>
#include <utility>

namespace Coop::Native
{
bool ActorCopies::DeleteSpawned(Actor& aActor)
{
    if (!aActor.IsTemporary() || aActor.IsDeleted())
        return true;
    // ObjectReference.Delete drops the model and queues collection. Never queue a
    // separate actor Disable, which can outlive the form (copy-lifecycle.md).
    // A pending DeleteFunctor names a form that is absent from the save (deletion-queue.md).
    const Deletion deletion{{aActor.GetHandle().handle.iBits, &aActor, aActor.formID, nullptr}};
    m_deletions.push_back(deletion);
    m_deleteJobs.store(std::make_shared<const Deletions>(m_deletions));
    const ScopedSet scope(s_issuing, &deletion);
    const bool accepted = aActor.Delete();
    deletion.signal->Returned(accepted, aActor.IsPersistent());
    if (deletion.signal->Finished() && (!accepted || !deletion.signal->Seen()))
        spdlog::warn("Copy {:08X} skipped collection (accepted={}, persistent={})", deletion.spawn.form, accepted,
                     aActor.IsPersistent());
    return aActor.IsDeleted();
}

void ActorCopies::QueueDelete(const void* apJob, uint32_t aHandle)
{
    if (s_issuing && s_issuing->spawn.handle == aHandle)
        s_issuing->signal->Submitted(apJob);
}

void ActorCopies::FinishDelete(const void* apJob, uint32_t aHandle)
{
    const auto pending = m_deleteJobs.load();
    if (!pending)
        return;
    for (const auto& deletion : *pending)
        if (deletion.spawn.handle == aHandle)
            deletion.signal->Ran(apJob);
}

void ActorCopies::CheckDeletions()
{
    if (s_issuing)
        return;
    const auto removed = std::erase_if(m_deletions, [](const Deletion& aDeletion) {
        // A lost handle also covers a queue discarded on load.
        const auto& spawn = aDeletion.spawn;
        return aDeletion.signal->Finished() || !Reference(spawn.handle).StillNames(spawn.identity, spawn.form);
    });
    if (removed)
        m_deleteJobs.store(m_deletions.empty() ? nullptr : std::make_shared<const Deletions>(m_deletions));
    if (!m_deletions.empty() && std::chrono::steady_clock::now() >= m_deletions.front().warnAt)
    {
        auto& oldest = m_deletions.front();
        oldest.warnAt = std::chrono::steady_clock::time_point::max();
        spdlog::warn("Saving blocked for 5 s by co-op deletion of {:08X} (handle {:08X}, functor seen={}, {} pending). "
                     "Close menus and resume play.",
                     oldest.spawn.form, oldest.spawn.handle, oldest.signal->Seen(), m_deletions.size());
    }
}

bool ActorCopies::Body::Matches(const Actor* apActor) const
{
    return apActor && identity == apActor && (!form || form == apActor->formID);
}

const ActorCopies::Body* ActorCopies::JobView::Find(const Actor* apActor) const
{
    const auto it = std::ranges::lower_bound(actors, apActor, std::less<const Actor*>{}, &Body::identity);
    return it != actors.end() && it->Matches(apActor) ? &*it : nullptr;
}

uint16_t ActorCopies::Level(const Actor* apActor) const
{
    const auto* jobs = m_jobs.Published();
    const auto* body = jobs ? jobs->Find(apActor) : nullptr;
    return body ? body->level : 0;
}

// The host's own scene may hold the visitor as an actor. In that case 37247 answers directly.
bool ActorCopies::CurrentScene(const Actor* apActor, BGSScene*& aScene) const
{
    const auto* jobs = m_jobs.Published();
    const auto* body = jobs ? jobs->Find(apActor) : nullptr;
    if (!body || !body->reportedScene)
        return false;
    aScene = body->scene;
    return true;
}

bool ActorCopies::CurrentPackage(const Actor* apActor, TESPackage*& aPackage) const
{
    const auto* jobs = m_jobs.Published();
    const auto* body = jobs ? jobs->Find(apActor) : nullptr;
    if (body)
        aPackage = body->package;
    return body != nullptr;
}

std::shared_ptr<std::atomic<bool>> ActorCopies::ChangeSignal(const Actor* apActor) const
{
    const auto* jobs = m_jobs.Published();
    const auto* body = jobs && apActor ? jobs->Find(apActor) : nullptr;
    return body ? body->changed : nullptr;
}

bool ActorCopies::Owns(const Actor* apActor) const
{
    const auto* jobs = m_jobs.Published();
    return jobs && jobs->Find(apActor);
}

bool ActorCopies::PlayerCopy(const Actor* apActor) const
{
    const auto* jobs = m_jobs.Published();
    const auto* body = jobs && apActor ? jobs->Find(apActor) : nullptr;
    return body && body->player;
}

ActorMode ActorCopies::Mode(const Actor* apActor) const
{
    if (!apActor)
        return ActorMode::Local;
    const auto* jobs = m_jobs.Published();
    return m_chooseMode(jobs && jobs->guest, apActor->formID == 0x14, jobs && jobs->Find(apActor));
}

std::optional<ActorKey> ActorCopies::GuestCopy(uint32_t aForm, bool aNpcOnly) const
{
    // The VM worker holds only its published view. A guest form number has no meaning on the host.
    const auto* jobs = m_jobs.Published();
    if (jobs && jobs->guest && aForm)
        for (const auto& body : jobs->actors)
            if ((!aNpcOnly || !body.player) && body.key.form == aForm)
                return body.key;
    return {};
}

std::optional<ActorKey> ActorCopies::Key(const Actor* apActor) const
{
    const auto* jobs = m_jobs.Published();
    if (const auto* body = jobs ? jobs->Find(apActor) : nullptr)
        return body->key;
    return {};
}

void ActorCopies::Publish()
{
    auto jobs = std::make_shared<JobView>();
    jobs->guest = m_guest;
    jobs->actors.reserve(m_entries.size());
    for (const auto& [id, entry] : m_entries)
    {
        jobs->actors.push_back(entry.body);
        jobs->actors.back().key = entry.key;
        auto& copy = jobs->actors.back();
        copy.player = entry.kind == CopyKind::Player;
        copy.reportedScene = SceneQuery{m_guest, copy.player}.FromReport();
    }
    std::ranges::sort(jobs->actors, std::less<const Actor*>{}, &Body::identity);
    for (const auto& [id, horse] : m_horses)
        if (horse.driven)
            jobs->driven.push_back(horse.entry.body);
    m_jobs.Publish(std::move(jobs));
}

ActorCopies::Entry* ActorCopies::Find(const ActorKey& aKey)
{
    const auto it = m_entries.find(aKey.body.actor);
    return it != m_entries.end() && it->second.key == aKey ? &it->second : nullptr;
}

Reference ActorCopies::Entry::Resolve() const
{
    return {handle, body.identity, key.form};
}

Reference ActorCopies::ResolveBody(ActorLife aBody) const
{
    if (const auto it = m_entries.find(aBody.actor); it != m_entries.end() && it->second.key.body == aBody)
        return it->second.Resolve();
    if (const auto it = m_horses.find(aBody.actor); it != m_horses.end() && it->second.entry.key.body == aBody)
        return it->second.entry.Resolve();
    return {};
}

Reference ActorCopies::Resolve(const ActorKey& aKey)
{
    if (const auto horse = m_horses.find(aKey.body.actor); horse != m_horses.end() && horse->second.entry.key == aKey)
        return horse->second.entry.Resolve();
    const auto* entry = Find(aKey);
    return entry ? entry->Resolve() : Reference{};
}

Reference ActorCopies::ResolvePlayer(const ActorKey& aKey) const
{
    const auto it = m_entries.find(aKey.body.actor);
    if (it == m_entries.end() || it->second.kind != CopyKind::Player)
        return {};
    const auto& key = it->second.key;
    if (key.world != aKey.world || key.body != aKey.body || key.form != aKey.form ||
        key.registration != aKey.registration)
        return {};
    return it->second.Resolve();
}

void ActorCopies::RenewPlayer(const ActorKey& aKey, ActorLife aNext)
{
    const auto ref = ResolvePlayer(aKey);
    auto* actor = ref.Get();
    if (!actor || aNext.actor != aKey.body.actor || actor->IsDead())
        return;
    auto& entry = m_entries.at(aKey.body.actor);
    entry.Furniture();
    entry.body.scene = nullptr;
    entry.body.package = nullptr;
    if (entry.graph)
        entry.graph->retired.store(true);
    entry.graph.reset();
    entry.model = nullptr;
    entry.placed = false;
    entry.body.goal.reset();
    entry.body.changed = std::make_shared<std::atomic<bool>>();
    ClearPerks(aKey.body, *actor);
    entry.key = {aKey.world, aNext, aKey.form, ++m_generation};
    Refresh(entry, *actor);
    RefreshOverlaps();
    Publish();
}

std::optional<ActorReport> ActorCopies::ReadPlayer() const
{
    if (!InWorld() || Creation::RaceMenu())
        return {};
    auto* player = PlayerCharacter::Get();
    auto* base = Cast<TESNPC>(player->baseForm);
    if (!base || !player->currentProcess)
        return {};
    auto looks = ReadLooks(*base);
    looks.tints = ReadTints(*player);
    return ActorReport{{}, std::move(looks), Clothing(*player), HeldItems(*player), Condition(*player)};
}

bool RegisteredActor::Matches(Actor* apActor) const
{
    if (!apActor || apActor != identity || !model || !graph || graph->retired.load() || apActor->GetNiNode() != model)
        return false;
    const void* current{};
    return apActor->GraphKey(0, &current) == graph->address && current == graph->manager;
}

std::vector<RegisteredActor> ActorCopies::Registrations() const
{
    std::vector<RegisteredActor> result;
    result.reserve(m_entries.size());
    for (const auto& [id, entry] : m_entries)
        result.push_back({entry.key, entry.handle, entry.body.identity, entry.model, entry.graph});
    return result;
}

void ActorCopies::Refresh(Entry& aEntry, Actor& aActor)
{
    const auto* model = aActor.GetNiNode();
    const void* manager{};
    const auto* graph = model ? aActor.GraphKey(0, &manager) : nullptr;
    if (aEntry.waiting || model != aEntry.model)
        aEntry.Hold(aActor);
    if (model != aEntry.model)
    {
        aEntry.model = model;
        aEntry.key.model = model ? ++m_generation : 0;
        aEntry.painted.clear();
        aEntry.body.goal.reset();
    }
    const auto& previous = aEntry.graph;
    if (previous ? previous->retired.load() || previous->address != graph || previous->manager != manager
                 : graph != nullptr)
    {
        const bool sameManager = graph && previous && !previous->retired.load() && previous->manager == manager;
        if (previous)
            previous->retired.store(true);
        aEntry.graph = graph ? std::make_shared<GraphLifetime>(manager, graph) : nullptr;
        aEntry.key.graph = graph ? ++m_generation : 0;
        // A different active graph can share the same manager and its existing dependent list.
        if (!sameManager)
            aEntry.dependent.reset();
        aEntry.linkedGraph = aEntry.dependent ? aEntry.key.graph : 0;
    }
    aEntry.material = model && CanPaint(&aActor);
    aEntry.process = aActor.currentProcess && aActor.currentProcess->middleProcess;
}

namespace
{
RaceModel PlayerModel(const TESRace* apRace, bool aFaceMaterial)
{
    if (!apRace)
        return {};
    RaceModel model{.faceGenHead = (apRace->raceFlags & TESRace::kFaceGenHead) != 0, .faceMaterial = aFaceMaterial};
    // Dawnguard's Vampire Lord race and body (actors E10). Resolve the installed plugin slot.
    constexpr uint32_t lord = 0x283a;
    if ((apRace->formID & 0xffffff) != lord)
        return model;
    const auto* mods = ModManager::Get();
    const auto* dlc = mods ? mods->GetByName("Dawnguard.esm") : nullptr;
    if (!dlc || !dlc->IsLoaded() || dlc->IsLite() || apRace->formID != dlc->GetFormId(lord))
        return model;
    const auto* armor = TESForm::GetById(dlc->GetFormId(0x11a84));
    if (armor && armor->formType == FormType::Armor && !armor->IsDeleted() && !armor->IsStillLoading())
        model.body = ItemId{armor->formID};
    return model;
}

bool CanReplaceBase()
{
    const auto* game = BGSSaveLoadGame::Get();
    return game && !game->IsSavingOrLoading();
}
} // namespace

std::vector<RegistrationChange> ActorCopies::Changes()
{
    std::vector<RegistrationChange> result;
    ServiceModels(result);
    for (auto it = m_entries.begin(); it != m_entries.end();)
    {
        auto& entry = it->second;
        const auto ref = entry.Resolve();
        auto* actor = ref.Get();
        if (!actor)
        {
            result.push_back({entry.key, {}});
            it = m_entries.erase(it);
            continue;
        }
        const auto before = entry.key;
        bool rerolled{};
        if (entry.kind == CopyKind::Placed)
        {
            if (actor->IsStillLoading())
            {
                if (!std::exchange(entry.loading, true))
                    result.push_back({before, before});
                ++it;
                continue;
            }
            rerolled = std::exchange(entry.loading, false) || actor->baseForm != entry.base;
            if (rerolled)
                entry.base = Cast<TESNPC>(actor->baseForm);
        }
        const bool hadMaterial = entry.material;
        const bool hadProcess = entry.process;
        Refresh(entry, *actor);
        // Queued hand changes can finish after the equip event. Only resolve slots on readback.
        std::array<uint32_t, 2> hands{};
        if (const auto* process = actor->currentProcess)
            for (size_t i = 0; i < hands.size(); ++i)
                if (const auto* form = process->equippedObject[i])
                    hands[i] = form->formID;
        const auto weapon = actor->actorState.GetWeaponState();
        const bool lostPaint = !entry.painted.empty() && !IsPainted(actor);
        if (lostPaint)
            entry.painted.clear();
        const bool resumeAppearance = entry.waitingForSave && CanReplaceBase();
        if (resumeAppearance)
            entry.waitingForSave = false;
        auto& signal = *entry.body.changed;
        const bool changed =
            signal.load(std::memory_order_relaxed) && signal.exchange(false, std::memory_order_acquire);
        const bool resume = entry.waitingForMenu && !ReadingItems();
        if (resume)
            entry.waitingForMenu = false;
        const bool finalDeath = entry.awaitingDeath &&
                                ActorState::LifeStateOf(actor->actorState.flags1) != ActorState::kLifeDying;
        if (finalDeath)
            entry.awaitingDeath = false;
        const bool lostName = !entry.name.empty() && entry.name != actor->GetDisplayFullName();
        if (resume || resumeAppearance || changed || finalDeath || rerolled || lostName || before != entry.key ||
            hadProcess != entry.process || hadMaterial != entry.material ||
            hands != entry.hands || weapon != entry.weaponState || lostPaint)
            result.push_back({before, entry.key});
        entry.hands = hands;
        entry.weaponState = weapon;
        ++it;
    }
    // A readback on the same registration leaves the immutable worker view intact.
    if (std::ranges::any_of(result,
                            [](const RegistrationChange& aChange) { return aChange.replacement != aChange.previous; }))
    {
        RefreshOverlaps();
        Publish();
    }
    return result;
}

std::optional<NativeActor> ActorCopies::Observe(WorldId aWorld, SubjectId aId) const
{
    const auto it = m_entries.find(aId);
    if (it == m_entries.end() || it->second.key.world != aWorld)
        return {};
    const auto& entry = it->second;
    const auto ref = entry.Resolve();
    auto* actor = ref.Get();
    if (actor && entry.kind == CopyKind::Placed && actor->IsStillLoading())
        return NativeActor{.key = entry.key, .loading = true};
    auto* npc = actor ? Cast<TESNPC>(actor->baseForm) : nullptr;
    if (!npc)
        return {};
    // Read back the whole body below, including synchronous changes from our own equip.
    // A callback during or after the read must still wake the next frame.
    static_cast<void>(entry.body.changed->exchange(false, std::memory_order_acquire));
    const bool player = entry.kind == CopyKind::Player;
    auto looks = player ? ReadLooks(*npc) : NpcLooks(*npc);
    if (!player)
        looks.name = actor->GetDisplayFullName();
    if (!entry.painted.empty() && IsPainted(actor))
        looks.tints = entry.painted;
    auto condition = Condition(*actor);
    // Compare the applied report, independently of what the host scene currently answers.
    condition.scene = entry.body.scene ? entry.body.scene->formID : 0;
    return NativeActor{entry.key,
                       entry.process,
                       std::move(looks),
                       Clothing(*actor),
                       HeldItems(*actor),
                       condition,
                       entry.awaitingDeath,
                       actor->actorState.IsWeaponChanging(),
                       player ? 0U : npc->formID,
                       false,
                       player ? PlayerModel(actor->race, entry.material) : RaceModel{}};
}

void ActorCopies::Create(WorldId aWorld, ActorLife aBody, CopyKind aKind, const Appearance& aLooks)
{
    if (m_entries.contains(aBody.actor) || !InWorld() || !ModManager::Get())
        return;
    if (aKind == CopyKind::Placed)
        return Adopt(aWorld, aBody);
    auto* npc = aKind == CopyKind::Player ? CreateBase(aLooks) : Cast<TESNPC>(TESForm::GetById(aLooks.base));
    if (!npc)
        return;
    ENGINE_FUNCTION(construct, 40245);
    ENGINE_FUNCTION(spawn, 13723);
    GamePtr<Actor> actor{construct(Memory::Allocate<Actor>())};
    // A fileless spawn needs explicit retirement across loads. This also applies to future object copies.
    actor->MarkPermanentlyDeleted();
    // Spawn can run actor jobs synchronously, before its handle has been returned.
    auto& entry = m_entries[aBody.actor];
    entry.kind = aKind;
    entry.base = npc;
    entry.body.identity = actor;
    Publish();

    auto* player = PlayerCharacter::Get();
    auto* cell = player->parentCell;
    if (aKind == CopyKind::Player)
        actor->SetNotShowOnStealthMeter(true);
    actor->SetLevelMod(4);
    actor->MarkChanged(0x40000000);
    actor->SetParentCell(cell);
    actor->SetBaseForm(npc);
    auto position = player->position;
    auto rotation = player->rotation;
    uint32_t handle{};
    spawn(ModManager::Get(), handle, npc, &position, &rotation, cell->cellFlags[0] & 1 ? cell : nullptr,
          player->GetWorldSpace(), actor, 0, 0, 0, 1);
    const Reference spawned(handle, actor, actor->formID);
    if (!actor->IsTemporary() || !spawned.Get())
    {
        // No process-list work for an allocation that was never registered.
        if (TESForm::GetById(actor->formID) == actor && !DeleteSpawned(**actor))
            spdlog::warn("Could not discard failed actor spawn {:08X}", actor->formID);
        m_entries.erase(aBody.actor);
        Publish();
        return;
    }

    entry.body.form = actor->formID;
    entry.key = {aWorld, aBody, actor->formID, ++m_generation};
    entry.handle = handle;
    if (SharesSpot(entry))
    {
        const Location spot{CellKey(*cell), position.x, position.y, position.z};
        RefreshOverlaps(entry.key.registration, &spot);
    }
    actor->SetPosition(position, true);
    actor->GetMagicCaster(MagicSystem::CastingSource::LEFT_HAND);
    actor->GetMagicCaster(MagicSystem::CastingSource::RIGHT_HAND);
    actor->GetMagicCaster(MagicSystem::CastingSource::OTHER);
    actor->formFlags &= 0xFFDFFFFF;
    Refresh(entry, **actor);
    Publish();
}

void ActorCopies::Retire(const PlaybackActor& aActor, const NpcDeparture& aDeparture)
{
    const auto& key = aActor.Key();
    auto* entry = Find(key);
    if (!entry)
        return;
    if (entry->perks)
    {
        const auto owner = entry->Resolve();
        if (owner.Get())
            ClearPerks(key.body, *owner.Get());
    }
    entry->Furniture();
    if (entry->kind == CopyKind::Placed)
        entry->ReleaseName();
    if (entry->kind != CopyKind::Placed && !Remove(entry->Original()))
    {
        if (!std::exchange(entry->warned, true))
            spdlog::warn("Could not retire actor {:08X}", key.form);
        return;
    }
    const auto retired = m_entries.extract(key.body.actor);
    RefreshOverlaps();
    Publish();
    if (retired.mapped().kind == CopyKind::Placed)
    {
        retired.mapped().Release();
        FollowDeparture(retired.mapped(), aDeparture);
    }
    const auto ref = retired.mapped().Resolve();
    if (auto* actor = ref.Get())
        UpdateModel(*actor);
}

bool ActorCopies::Remove(const Spawn& aSpawn)
{
    // A skipped actor can stay alive through 35566. Re-resolve the original handle,
    // address and form before comparing the base and spawn marker.
    const Reference ref(aSpawn.handle, aSpawn.identity, aSpawn.form);
    auto* actor = ref.Get();
    if (!actor)
        return true;
    if (actor->baseForm != aSpawn.base || !actor->IsPermanentlyDeleted())
    {
        spdlog::warn("Skipping retirement of {:08X}, base matches={} flags={:04X}", aSpawn.form,
                     actor->baseForm == aSpawn.base, actor->inGameFormFlags);
        return true;
    }
    return DeleteSpawned(*actor);
}

bool ActorCopies::FinishRetirements(uint64_t aNowMs)
{
    return m_pending.Drain(
        aNowMs, [this](const Spawn& aSpawn) { return Remove(aSpawn); },
        [](const Spawn& aSpawn) {
            spdlog::warn("Giving up retirement of {:08X} after repeated delete failures", aSpawn.form);
        });
}

void ActorCopies::Clear(CopyCleanup aCleanup)
{
    {
        const std::lock_guard lock(m_factionLock);
        m_changedFactions.clear();
    }
    m_followers.clear();
    m_originalFollowers.clear();
    (void)ChangedValues();
    ClearOverlaps();
    const bool replaced = aCleanup != CopyCleanup::Leave;
    // PreparingLoad is the early guard for a native replacement. Also withdraw on
    // the frame thread here, including disconnects that skipped the load callback.
    if (replaced)
        DetachJobs();
    if (!replaced)
        for (auto& [id, entry] : m_entries)
            entry.Furniture();
    ReleaseGuest(replaced);
    // Release can synchronously ask for the next package (37474 -> 39213).
    DetachJobs();
    for (auto& [id, entry] : m_entries)
    {
        if (!replaced)
            entry.Release();
        if (entry.kind == CopyKind::Placed)
        {
            if (!replaced)
                entry.ReleaseName();
            continue;
        }
        if (!replaced && entry.perks)
        {
            const auto owner = entry.Resolve();
            if (owner.Get())
                ClearPerks(entry.key.body, *owner.Get());
        }
        const auto spawn = entry.Original();
        if (aCleanup == CopyCleanup::AfterLoad || !Remove(spawn))
            m_pending.Defer(spawn);
    }
    m_entries.clear();
    m_jobs.Reset();
}

void ActorCopies::SetAppearance(const PlaybackActor& aActor, const Appearance& aLooks)
{
    auto* entry = Find(aActor.Key());
    if (!entry)
        return;
    const auto ref = entry->Resolve();
    auto* actor = ref.Get();
    if (!actor || entry->kind != CopyKind::Player || actor->baseForm != entry->base || !entry->base->IsTemporary())
        return;

    // A refused build sleeps until Changes wakes this registration. Keep the latest target in Copies.
    entry->waitingForSave = !CanReplaceBase();
    if (entry->waitingForSave)
        return;
    // QueuedHead may still be reading the previous NPC. Install a new private base,
    // leaving the previous one to Skyrim as in leveled-copy-base.md.
    auto* next = CreateBase(aLooks);
    if (!next)
        return;
    if (entry->body.level)
    {
        next->actorData.flags &= ~TESActorBaseData::PC_LEVEL_MULT;
        next->actorData.level = entry->body.level;
    }
    const bool raceChanged = actor->race != next->raceForm.race;
    ClearPerks(entry->key.body, *actor);
    actor->SetBaseForm(next);
    if (actor->baseForm != next)
        return;
    entry->base = next;
    entry->painted.clear();
    if (raceChanged)
        actor->SwitchRace(next->raceForm.race, false);
    else
        actor->DoReset3D(true);
}

void ActorCopies::Paint(const PlaybackActor& aActor, const std::vector<Tints::Entry>& aTints)
{
    auto* entry = Find(aActor.Key());
    if (!entry)
        return;
    const auto ref = entry->Resolve();
    if (auto* actor = ref.Get(); actor && PaintFace(actor, aTints))
        entry->painted = aTints;
}
} // namespace Coop::Native
