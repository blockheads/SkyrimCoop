#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraLeveledCreature.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/Core.h>
#include <Functions/References.h>
#include <Primitives.h>
#include <RTTI.h>
#include <TES.h>
#include <TESQueuedHandles.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Appearance.h>
#include <adapters/Actors/Outfit.h>
#include <adapters/Actors/Reference.h>
#include <adapters/World/Loaded.h>
#include <algorithm>
#include <copy/CopyTypes.h>
#include <core/ProfileTypes.h>
#include <string_view>
#include <utility>

namespace Coop::Native
{
namespace
{
// 12768 reads the cached string before generating the alias message. Leave the quest,
// instance and message intact. Empty the cache on retirement to regenerate the local name.
bool ReplaceAliasText(ExtraDataList& aExtras, const char* apName, std::string_view aExpected = {})
{
    BSFixedString incoming(apName);
    bool replaced{};
    {
        const BSWriteLockGuard guard(aExtras.lock);
        auto* text = static_cast<ExtraTextDisplayData*>(aExtras.GetByTypeUnlocked(ExtraDataType::TextDisplayData));
        if (text && (text->pOwnerQuest || text->pDisplayNameText) &&
            (aExpected.empty() || text->DisplayName.Is(aExpected)))
        {
            std::swap(text->DisplayName.data, incoming.data);
            replaced = true;
        }
    }
    if (incoming.data)
        incoming.Release(); // Drop the displaced pool reference outside the extra-list lock.
    return replaced;
}

// Reloading a model can change the process lists. Finish copying the handles before resolving any actor.
void AppendHandles(std::vector<uint32_t>& aHandles, const GameArray<uint32_t>& aList)
{
    if (aList.data && aList.length)
        aHandles.insert(aHandles.end(), aList.data, aList.data + aList.length);
}

bool IsQueuedLoad(uint32_t aHandle)
{
    // Finish (13022) can leave the queued byte set. Use QueueReference's duplicate check.
    POINTER_SKYRIMSE(TESQueuedHandles*, queuedHandles, 400332);
    auto* queue = queuedHandles.Get() ? *queuedHandles.Get() : nullptr;
    if (!queue)
        return false;
    ENGINE_FUNCTION(crc, 68220);
    uint32_t hash{};
    crc(hash, aHandle);
    const BSReadLockGuard guard(queue->lock);
    const auto* job = queue->jobs.Find(aHandle, hash);
    return job && job->value;
}

} // namespace

void ActorCopies::Entry::ReloadBase(Actor& aActor)
{
    const auto reload = DecideBaseReload(aActor.GetNiNode() != nullptr, IsQueuedLoad(handle), aActor.IsDisabled());
    reloadModel = reload == BaseReload::AfterLoad;
    if (reload == BaseReload::Now)
        aActor.Reload3D();
}

TESNPC* ActorCopies::MatchTemplate(Actor& aActor, TESNPC& aBase, uint32_t aPick)
{
    if (!aBase.IsTemporary())
        return &aBase;
    const auto* current = aBase.GetTemplateBase();
    if (current && current->formID == aPick)
        return &aBase;

    // ExtraLeveledCreature retains the original leveled base and the selected template. A queued
    // head may still read the old temporary NPC. Leave that NPC for Skyrim to reclaim.
    auto* extra = static_cast<ExtraLeveledCreature*>(aActor.extraData.GetByType(ExtraDataType::LeveledCreature));
    auto* original = extra ? Cast<TESNPC>(extra->originalBase) : nullptr;
    auto* pick = Cast<TESNPC>(TESForm::GetById(aPick));
    if (!original || !pick || pick->IsTemporary() || pick->IsDeleted())
        return nullptr;
    auto* built = TESNPC::BuildLeveled(original, pick);
    if (!built || !built->IsTemporary())
        return nullptr;
    ++m_leveledPicks;
    extra->templateBase = pick;
    aActor.SetBaseForm(built);
    if (aActor.baseForm != built)
        return nullptr;
    aActor.UnsetChanged(TESObjectREFR::CHANGE_REFR_BASEOBJECT);
    return built;
}

Appearance NpcLooks(const TESNPC& aBase)
{
    auto looks = ReadLooks(aBase);
    const auto* pick = aBase.IsTemporary() ? aBase.GetTemplateBase() : &aBase;
    looks.base = pick ? pick->formID : 0;
    return looks;
}

void ActorCopies::Resurrect(Actor* apActor, bool aReset, void (*apReal)(Actor*, bool))
{
    const bool dead = apActor && apActor->IsDead();
    apReal(apActor, aReset);
    if (dead)
        RecordRevival(apActor);
}

void ActorCopies::FinishReanimate(Actor* apActor, void (*apReal)(Actor*))
{
    // 38820 can also be called without a reanimator. Only the actual transition starts a life.
    const bool dead = apActor && apActor->IsDead();
    apReal(apActor);
    if (dead)
        RecordRevival(apActor);
}

void ActorCopies::RecordRevival(Actor* apActor)
{
    if (apActor->formID != 0x14 && Mode(apActor) == ActorMode::Local && !apActor->IsDead())
    {
        const std::lock_guard guard(m_modelLock);
        m_revived[apActor->formID] = apActor;
    }
}

void ActorCopies::RecordDeath(const Actor* apActor)
{
    if (apActor && apActor->formID != 0x14 && Mode(apActor) == ActorMode::Local && apActor->IsDead())
    {
        const std::lock_guard guard(m_modelLock);
        m_deaths.insert(apActor->formID);
    }
}

std::set<uint32_t> ActorCopies::Deaths()
{
    const std::lock_guard guard(m_modelLock);
    return std::exchange(m_deaths, {});
}

std::optional<std::vector<NpcObservation>> ActorCopies::ReadNpcs()
{
    const auto* lists = ProcessLists::Get();
    if (!InWorld() || !lists || (lists->highActorHandleArray.length && !lists->highActorHandleArray.data) ||
        (lists->middleHighActorHandleArray.length && !lists->middleHighActorHandleArray.data))
        return {};
    std::vector<uint32_t> handles;
    AppendHandles(handles, lists->highActorHandleArray);
    AppendHandles(handles, lists->middleHighActorHandleArray);
    std::map<uint32_t, const Actor*> revived;
    {
        const std::lock_guard guard(m_modelLock);
        revived.swap(m_revived);
    }
    std::map<uint32_t, NpcFace> faces;
    std::vector<NpcObservation> result;
    result.reserve(handles.size());
    for (const auto handle : handles)
    {
        const Reference ref(handle);
        auto* actor = ref.Get();
        if (!actor || actor->formID == 0x14 || actor->IsDisabled() || Owns(actor))
            continue;
        auto& row = result.emplace_back(NpcObservation{actor->formID, handle});
        const auto previous = revived.find(row.form);
        row.revived = previous != revived.end() && previous->second == actor;
        row.teammate = (actor->flags1 & Actor::kPlayerTeammate) != 0;
        const auto* npc = Cast<TESNPC>(actor->baseForm);
        if (!npc || !actor->parentCell || !actor->currentProcess)
            continue;
        row.fighting = actor->GetCombatState() == 1;
        // Middle-high actors have a position and a base even with no attached 3D.
        // A new model, base or handle invalidates the face read, including a rerolled leveled NPC.
        const auto* model = actor->GetNiNode();
        auto& face = faces[handle];
        const auto found = m_faces.find(handle);
        if (found != m_faces.end() && found->second.base == npc && found->second.model == model)
            face = std::move(found->second);
        else
        {
            const Profile::ActorCalls::Measure timer(Profile::ActorCalls::npcAppearance);
            face = {npc, model, NpcLooks(*npc)};
        }
        if (!face.looks.base || face.looks.base >= 0xff000000 || !face.looks.race)
        {
            faces.erase(handle);
            continue;
        }
        // Quest aliases can rename a reference independently of its base or 3D.
        face.looks.name = actor->GetDisplayFullName();
        row.actor = ActorReport{{}, face.looks, Clothing(*actor), HeldItems(*actor), Condition(*actor)};
    }
    m_faces = std::move(faces);
    return result;
}

bool ActorCopies::KeepName(const ExtraTextDisplayData* apText) const
{
    // 25111 walks every named alias, including a different alias of the same quest.
    static_assert(ExtraTextDisplayData::kCustomName == -2);
    const auto* jobs = m_jobs.Published();
    if (!jobs || !apText)
        return false;
    const NameCache cache{apText->pDisplayNameText != nullptr, apText->pOwnerQuest != nullptr, apText->iOwnerInstance};
    const CustomName current{apText, apText->DisplayName.data};
    return cache.Keep(std::ranges::find(jobs->actors, current, &Body::customName) != jobs->actors.end());
}

void ActorCopies::Entry::ReleaseName() const
{
    if (name.empty())
        return;
    const auto ref = Resolve();
    auto* actor = ref.Get();
    if (!actor)
        return;
    auto& extras = actor->extraData;
    if (!body.customName.text)
    {
        ReplaceAliasText(extras, "", name);
        return;
    }
    {
        const BSReadLockGuard guard(extras.lock);
        const auto* text = static_cast<const ExtraTextDisplayData*>(
            extras.GetByTypeUnlocked(ExtraDataType::TextDisplayData));
        if (text != body.customName.text || text->DisplayName.data != body.customName.pooled || text->pOwnerQuest ||
            text->pDisplayNameText || text->iOwnerInstance != ExtraTextDisplayData::kCustomName)
            return; // A later native rename owns the reference now.
    }
    if (previousName)
        extras.SetCustomName(previousName->c_str());
    else
        extras.RemoveByType(ExtraDataType::TextDisplayData);
}

void ActorCopies::Choose(const PlaybackActor& aActor, const NpcChoice& aChoice)
{
    auto* entry = Find(aActor.Key());
    if (!entry || entry->kind == CopyKind::Player)
        return;
    const auto ref = entry->Resolve();
    auto* actor = ref.Get();
    auto* base = actor ? Cast<TESNPC>(actor->baseForm) : nullptr;
    if (!base)
        return;
    if (aChoice.pick && entry->kind == CopyKind::Placed)
    {
        auto* built = MatchTemplate(*actor, *base, aChoice.pick);
        if (!built || actor->baseForm != built)
            return;
        if (built != base)
            entry->ReloadBase(*actor);
        entry->base = built;
        Refresh(*entry, *actor);
        Publish();
    }
    const auto written = entry->WriteName(*actor, aChoice.name);
    if (std::exchange(entry->body.customName, written) != written)
        Publish();
}

ActorCopies::CustomName ActorCopies::Entry::WriteName(Actor& aActor, const std::string& aName)
{
    const std::string shown = aActor.GetDisplayFullName();
    if (aName.empty() || aName == shown)
    {
        if (name == shown)
            return body.customName;
        name.clear();
        previousName.reset();
        return {};
    }
    auto& extras = aActor.extraData;
    if (name.empty())
    {
        previousName.reset();
        const BSReadLockGuard guard(extras.lock);
        const auto* text = static_cast<const ExtraTextDisplayData*>(
            extras.GetByTypeUnlocked(ExtraDataType::TextDisplayData));
        if (text && !text->pDisplayNameText && !text->pOwnerQuest)
            previousName = shown;
    }
    name.clear();
    if (!extras.SetCustomName(aName.c_str()))
    {
        if (ReplaceAliasText(extras, aName.c_str()))
            name = aActor.GetDisplayFullName();
        return {};
    }
    const BSReadLockGuard guard(extras.lock);
    const auto* text = static_cast<const ExtraTextDisplayData*>(extras.GetByTypeUnlocked(ExtraDataType::TextDisplayData));
    if (!text || !text->DisplayName.Is(aName))
        return {};
    name = text->DisplayName.data;
    return {text, text->DisplayName.data};
}

void ActorCopies::Adopt(WorldId aWorld, ActorLife aBody)
{
    const auto form = static_cast<uint32_t>(aBody.actor);
    auto* actor = Cast<Actor>(TESForm::GetById(form));
    auto* base = actor && !actor->IsDeleted() && !actor->IsStillLoading() ? Cast<TESNPC>(actor->baseForm) : nullptr;
    const auto handle = base ? actor->GetHandle().handle.iBits : 0;
    const Reference ref(handle, actor, form);
    if (!base || !ref.Get() || (!actor->parentCell && !actor->IsPersistent()))
    {
        m_missing[form] = {aWorld, aBody};
        return;
    }
    auto& entry = m_entries[aBody.actor];
    entry.kind = CopyKind::Placed;
    entry.key = {aWorld, aBody, form, ++m_generation};
    entry.handle = handle;
    entry.body = {actor, form};
    entry.base = base;
    Publish();
    if (actor->IsDisabled())
        actor->EnableImpl();
    UpdateModel(*actor);
    Refresh(entry, *actor);
    Publish();
}

void ActorCopies::BeginGuest()
{
    m_guest = true;
    Publish();
    const auto* lists = ProcessLists::Get();
    if (!lists)
        return;
    std::vector<uint32_t> handles;
    AppendHandles(handles, lists->highActorHandleArray);
    AppendHandles(handles, lists->middleHighActorHandleArray);
    for (const auto handle : handles)
    {
        const Reference ref(handle);
        if (auto* actor = ref.Get())
            UpdateModel(*actor);
    }
}

bool ActorCopies::RefuseModel(TESObjectREFR* apReference)
{
    if (!apReference || apReference->formType != Actor::Type)
        return false;
    auto* actor = static_cast<Actor*>(apReference);
    if (Mode(actor) != ActorMode::Hidden)
        return false;
    const auto handle = actor->GetHandle().handle.iBits;
    const std::lock_guard guard(m_modelLock);
    // Adoption publishes before inspecting the mark. A racing loader either leaves a mark
    // for the frame thread or sees the new owner here and loads normally.
    if (Mode(actor) != ActorMode::Hidden)
        return false;
    m_refused.insert(handle);
    return true;
}

void ActorCopies::FinishedLoading(uint32_t aHandle)
{
    const auto jobs = m_jobs.Pin();
    if (!jobs)
        return;
    if (jobs->guest)
    {
        const std::lock_guard guard(m_modelLock);
        m_finished.insert(aHandle);
    }
    // 13022/13023 run on the main thread after attachment. Cover the render before
    // the next Changes() assigns a new model generation. Never hold a loader lock here.
    if (jobs->actors.empty())
        return;
    const Reference ref(aHandle);
    auto* actor = ref.Get();
    const auto* body = actor ? jobs->Find(actor) : nullptr;
    if (auto* entry = body ? Find(body->key) : nullptr;
        entry && entry->handle == aHandle && actor->GetNiNode() != entry->model)
        entry->Hold(*actor);
}

void ActorCopies::UpdateModel(Actor& aActor)
{
    if (Mode(&aActor) == ActorMode::Hidden)
    {
        if (aActor.GetNiNode() && !aActor.IsDisabled())
            aActor.Reload3D();
        return;
    }
    const auto handle = aActor.GetHandle().handle.iBits;
    const bool attached = aActor.GetNiNode() != nullptr;
    {
        const std::lock_guard guard(m_modelLock);
        if (!m_refused.contains(handle))
            return;
        if (attached)
        {
            m_refused.erase(handle);
            return;
        }
    }
    ENGINE_FUNCTION(loaded, 13308);
    ENGINE_FUNCTION(priority, 13321);
    ENGINE_FUNCTION(queue, 13057);
    POINTER_SKYRIMSE(void*, queuedHandles, 400332);
    auto* tes = TES::Get();
    auto* cell = aActor.parentCell;
    if (tes && cell && !aActor.IsDeleted() && !aActor.IsDisabled() && loaded(tes, cell, false))
        queue(*queuedHandles.Get(), &aActor, priority(tes, cell, false), false);
}

void ActorCopies::ServiceModels(std::vector<RegistrationChange>& aChanges)
{
    std::set<uint32_t> finished;
    {
        const std::lock_guard guard(m_modelLock);
        finished.swap(m_finished);
    }
    for (const auto handle : finished)
    {
        const Reference ref(handle);
        if (auto* actor = ref.Get())
            UpdateModel(*actor);
    }
    std::erase_if(m_missing, [&aChanges](const auto& aRow) {
        const auto* actor = Cast<Actor>(TESForm::GetById(aRow.first));
        if (!actor || actor->IsDeleted() || actor->IsStillLoading() || (!actor->parentCell && !actor->IsPersistent()))
            return false;
        aChanges.push_back({aRow.second, {}});
        return true;
    });
}

void ActorCopies::ReleaseGuest(bool aReplaced)
{
    m_faces.clear();
    m_leveledPicks = 0;
    m_guest = false;
    Publish();
    m_missing.clear();
    std::set<uint32_t> refused;
    {
        const std::lock_guard guard(m_modelLock);
        m_revived.clear();
        m_deaths.clear();
        m_finished.clear();
        refused = m_refused;
    }
    if (!aReplaced)
        for (const auto handle : refused)
        {
            const Reference ref(handle);
            if (auto* actor = ref.Get())
                UpdateModel(*actor);
        }
    const std::lock_guard guard(m_modelLock);
    m_refused.clear();
}
} // namespace Coop::Native
