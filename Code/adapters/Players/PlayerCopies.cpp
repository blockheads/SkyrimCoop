#include <AI/AIProcess.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/Actor.h>
#include <Functions/References.h>
#include <Memory.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TES.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Players/Appearance.h>
#include <adapters/Players/FacePaint.h>
#include <adapters/Players/Outfit.h>
#include <adapters/Players/PlayerCopies.h>
#include <adapters/Players/Reference.h>
#include <algorithm>

namespace Coop::Native
{
bool PlayerCopies::Body::Matches(const Actor* apActor) const
{
    return apActor && identity == apActor && (!form || form == apActor->formID);
}

bool PlayerCopies::Owns(const Actor* apActor) const
{
    const auto jobs = m_jobs.load();
    return jobs && std::ranges::any_of(*jobs, [apActor](const Body& aBody) { return aBody.Matches(apActor); });
}

void PlayerCopies::Publish()
{
    auto jobs = std::make_shared<std::vector<Body>>();
    for (const auto& [id, entry] : m_entries)
        jobs->push_back(entry.body);
    m_jobs.store(std::move(jobs));
}

PlayerCopies::Entry* PlayerCopies::Find(const ActorKey& aKey)
{
    const auto it = m_entries.find(aKey.body.actor);
    return it != m_entries.end() && it->second.key == aKey ? &it->second : nullptr;
}

Reference PlayerCopies::Entry::Resolve() const
{
    return {handle, body.identity, key.form};
}

Reference PlayerCopies::Resolve(const ActorKey& aKey)
{
    const auto* entry = Find(aKey);
    return entry ? entry->Resolve() : Reference{};
}

std::optional<ActorReport> PlayerCopies::ReadPlayer() const
{
    if (!InWorld())
        return {};
    auto* player = PlayerCharacter::Get();
    auto* base = Cast<TESNPC>(player->baseForm);
    if (!base || !player->currentProcess)
        return {};
    auto looks = ReadLooks(*base);
    looks.tints = ReadTints(*player);
    return ActorReport{{}, std::move(looks), Clothing(*player), HeldItems(*player), Condition(*player)};
}

std::vector<CopyGraph> PlayerCopies::Graphs() const
{
    std::vector<CopyGraph> result;
    for (const auto& [id, entry] : m_entries)
        if (entry.graph && !entry.graph->retired.load())
            result.push_back({entry.key, entry.body.identity, entry.graph});
    return result;
}

void PlayerCopies::Refresh(Entry& aEntry, Actor& aActor)
{
    const auto* model = aActor.GetNiNode();
    const void* manager{};
    const auto* graph = model ? aActor.GraphKey(0, &manager) : nullptr;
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
        if (previous)
            previous->retired.store(true);
        aEntry.graph = graph ? std::make_shared<GraphLifetime>(manager, graph) : nullptr;
        aEntry.key.graph = graph ? ++m_generation : 0;
    }
    aEntry.material = model && CanPaint(&aActor);
    aEntry.process = aActor.currentProcess && aActor.currentProcess->middleProcess;
}

std::vector<RegistrationChange> PlayerCopies::Changes()
{
    std::vector<RegistrationChange> result;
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
        const bool hadMaterial = entry.material;
        const bool hadProcess = entry.process;
        const auto hands = entry.hands;
        Refresh(entry, *actor);
        entry.hands = HeldItems(*actor);
        const bool lostPaint = !entry.painted.empty() && !IsPainted(actor);
        if (lostPaint)
            entry.painted.clear();
        if (before != entry.key || hadProcess != entry.process || hadMaterial != entry.material ||
            hands != entry.hands || lostPaint)
            result.push_back({before, entry.key});
        ++it;
    }
    if (!result.empty())
        Publish();
    return result;
}

std::optional<NativeActor> PlayerCopies::Observe(WorldId aWorld, SubjectId aId) const
{
    const auto it = m_entries.find(aId);
    if (it == m_entries.end() || it->second.key.world != aWorld)
        return {};
    const auto& entry = it->second;
    const auto ref = entry.Resolve();
    auto* actor = ref.Get();
    auto* npc = actor ? Cast<TESNPC>(actor->baseForm) : nullptr;
    if (!npc)
        return {};
    auto looks = ReadLooks(*npc);
    if (!entry.painted.empty() && IsPainted(actor))
        looks.tints = entry.painted;
    return NativeActor{entry.key,        entry.process,     std::move(looks),
                       Clothing(*actor), HeldItems(*actor), Condition(*actor)};
}

void PlayerCopies::Create(WorldId aWorld, ActorLife aBody, const Appearance& aLooks)
{
    if (m_entries.contains(aBody.actor) || !InWorld() || !ModManager::Get())
        return;
    auto* npc = CreateBase(aLooks);
    if (!npc)
        return;
    ENGINE_FUNCTION(construct, 40245);
    ENGINE_FUNCTION(spawn, 13723);
    GamePtr<Actor> actor{construct(Memory::Allocate<Actor>())};
    actor->SetSkipSaveFlag(true);
    // Spawn can run actor jobs synchronously, before its handle has been returned.
    auto& entry = m_entries[aBody.actor];
    entry.base = npc;
    entry.body.identity = actor;
    Publish();

    auto* player = PlayerCharacter::Get();
    auto* cell = player->parentCell;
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
        if (actor->IsTemporary() && !actor->IsDeleted())
        {
            actor->DisableImpl();
            actor->SetDelete(true);
        }
        m_entries.erase(aBody.actor);
        Publish();
        return;
    }

    actor->SetPosition(position, true);
    actor->GetMagicCaster(MagicSystem::CastingSource::LEFT_HAND);
    actor->GetMagicCaster(MagicSystem::CastingSource::RIGHT_HAND);
    actor->GetMagicCaster(MagicSystem::CastingSource::OTHER);
    actor->formFlags &= 0xFFDFFFFF;
    entry.body.form = actor->formID;
    entry.key = {aWorld, aBody, actor->formID, ++m_generation};
    entry.handle = handle;
    Refresh(entry, **actor);
    Publish();
}

void PlayerCopies::Retire(const PlaybackActor& aActor)
{
    const auto& key = aActor.Key();
    const auto* entry = Find(key);
    if (!entry)
        return;
    if (!Remove(*entry))
        return;
    m_entries.erase(key.body.actor);
    Publish();
}

bool PlayerCopies::Remove(const Entry& aEntry)
{
    const auto ref = aEntry.Resolve();
    if (auto* actor = ref.Get(); actor && actor->IsTemporary())
    {
        actor->DisableImpl();
        return actor->IsDeleted() || actor->SetDelete(true);
    }
    return true;
}

bool PlayerCopies::Clear(bool aReplaced)
{
    if (aReplaced)
        m_entries.clear();
    else
        std::erase_if(m_entries, [](const auto& aRow) { return Remove(aRow.second); });
    Publish();
    return m_entries.empty();
}

void PlayerCopies::SetAppearance(const PlaybackActor& aActor, const Appearance& aLooks)
{
    auto* entry = Find(aActor.Key());
    if (!entry)
        return;
    const auto ref = entry->Resolve();
    auto* actor = ref.Get();
    if (!actor || actor->baseForm != entry->base || !entry->base->IsTemporary())
        return;

    // QueuedHead may still be reading the previous NPC. Install a new private base,
    // leaving the previous one to Skyrim as in leveled-copy-base.md.
    auto* next = CreateBase(aLooks);
    if (!next)
        return;
    const bool raceChanged = actor->race != next->raceForm.race;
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

void PlayerCopies::Paint(const PlaybackActor& aActor, const std::vector<Tints::Entry>& aTints)
{
    auto* entry = Find(aActor.Key());
    if (!entry)
        return;
    const auto ref = entry->Resolve();
    if (auto* actor = ref.Get(); actor && PaintFace(actor, aTints))
        entry->painted = aTints;
}
} // namespace Coop::Native
