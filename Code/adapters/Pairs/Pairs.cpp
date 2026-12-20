#include <AI/AIProcess.h>
#include <AI/Movement/PlayerControls.h>
#include <Animation/GraphModel.h>
#include <Animation/GraphReference.h>
#include <BSAnimationGraphManager.h>
#include <Camera/PlayerCamera.h>
#include <Forms/TESObjectCELL.h>
#include <Havok/bhkCharacterController.h>
#include <Misc/MiddleProcess.h>
#include <Utils.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Animation/ActorAnimation.h>
#include <adapters/Pairs/Pairs.h>
#include <algorithm>
#include <vector>

namespace Coop::Native
{
void Pairs::Publish(std::shared_ptr<PairCallbacks> aInput, uint64_t aTick, std::span<const ActorSource> aSources,
                    const CopyView& aActors)
{
    DrainDiscarded();
    const auto view = aInput ? aInput->Read() : nullptr;
    if (!view || view->world != aActors.world)
        return;
    {
        std::lock_guard guard(m_lock);
        if (m_detached || (m_input && m_input != aInput))
            return;
        if (!m_input)
        {
            m_input = aInput;
            m_graphReader.Publish(std::make_shared<GraphReader>(aInput));
        }
    }
    // Resolve every handle, read graphs and build the replacement outside both locks.
    // Only merge concurrent swing/scene edits and exchange the completed map under m_lock.
    std::map<SubjectId, Entry> next;
    const auto bind = [&](const PairBinding& binding) {
        const auto& key = binding.key;
        if (key.world != view->world || !key.registration || !key.model || !key.graph || key.body.life == LifeId{} ||
            key.body.actor == SubjectId{} || (!binding.copy && !binding.player && !binding.handle))
            return;
        const auto ref = binding.copy ? m_copies.Resolve(key) : Reference(ActorSource{key.body, key.form, binding.handle});
        auto* actor = ref.Get();
        if (!actor || actor->formID != key.form || actor->IsDeleted())
            return;
        Entry row{binding, aInput, actor, Engine::GraphModel(*actor)};
        row.binding.handle = actor->GetHandle().handle.iBits;
        row.graph = actor->GraphKey(0, &row.manager);
        if (row.model && row.graph && row.binding.handle != *TESObjectREFR::GetNullHandle())
            next.emplace(key.body.actor, row);
    };
    for (const auto& source : aSources)
        if (const auto graph = m_animation.ObserveGraph(view->world, source.body))
            bind({graph->key, source.handle, source.body == view->local, false});
    for (const auto& [id, row] : aActors.actors)
    {
        if (!row.binding || row.binding->body != row.record.actor.body)
            continue;
        const auto graph = m_animation.ObserveGraph(view->world, row.binding->body);
        if (graph && graph->key == *row.binding)
            bind({graph->key, 0, row.record.player, true});
    }

    std::lock_guard guard(m_lock);
    if (m_detached || m_input != aInput)
        return;
    m_tick = aTick;
    for (auto& [id, row] : next)
    {
        const auto it = m_actors.find(id);
        if (it == m_actors.end())
            continue;
        const auto& old = it->second;
        if (old.binding.key != row.binding.key || old.binding.handle != row.binding.handle ||
            old.binding.copy != row.binding.copy || old.binding.player != row.binding.player ||
            old.identity != row.identity || old.model != row.model || old.manager != row.manager || old.graph != row.graph)
            continue;
        row = old;
        // PairEnd may precede KillActor in the same native update. After it only accepted jobs survive.
        if (row.scene)
            row.scene->finishing = false;
    }
    m_actors.swap(next);
}

void Pairs::DetachJobs()
{
    std::shared_ptr<PairCallbacks> input;
    {
        std::lock_guard guard(m_lock);
        input = m_input;
        m_detached = bool(input);
        if (input)
            m_graphReader.Detach();
    }
    if (input)
        input->Detach();
}

void Pairs::Forget(const void* apManager)
{
    std::lock_guard guard(m_lock);
    std::erase_if(m_actors, [apManager](const auto& aRow) { return aRow.second.manager == apManager; });
}

void Pairs::Clear(const PairCallbacks& aInput, bool aReplaced)
{
    // A linked task keeps its detached inbox until dispatch or discard. Its identity
    // must still be consumed if the replacement world reuses the victim's handle.
    std::map<SubjectId, Entry> retired;
    {
        std::lock_guard guard(m_lock);
        if (m_input.get() != &aInput)
            return;
        retired.swap(m_actors);
        m_input.reset();
        m_graphReader.Reset();
        aReplaced = aReplaced || m_detached;
        m_detached = false;
    }
    if (!aReplaced)
        ReleasePending(aInput);
    DrainDiscarded(aReplaced ? nullptr : &aInput);
}

InstanceId Pairs::ReserveInstance()
{
    std::lock_guard guard(m_lock);
    return InstanceId{++m_nextInstance};
}

uint64_t Pairs::Tick() const
{
    std::lock_guard guard(m_lock);
    return m_tick;
}

std::optional<Pairs::Entry> Pairs::Read(ActorLife aBody) const
{
    std::lock_guard guard(m_lock);
    const auto it = m_actors.find(aBody.actor);
    if (!m_detached && it != m_actors.end() && it->second.binding.key.body == aBody)
        return it->second;
    return {};
}

std::optional<Pairs::Entry> Pairs::Read(const ActorKey& aKey) const
{
    auto row = Read(aKey.body);
    if (row && row->binding.key == aKey)
        return row;
    return {};
}

std::optional<Pairs::Entry> Pairs::Identify(const Actor* apActor) const
{
    if (!apActor)
        return {};
    std::optional<Entry> found;
    {
        std::lock_guard guard(m_lock);
        if (m_detached)
            return {};
        for (const auto& [id, row] : m_actors)
            if (row.identity == apActor && row.binding.key.form == apActor->formID)
            {
                found = row;
                break;
            }
    }
    if (found && found->binding.handle != apActor->GetHandle().handle.iBits)
        return {};
    return found;
}

bool Pairs::Current(const Entry& aEntry, Actor* apActor) const
{
    if (!apActor || apActor != aEntry.identity || !apActor->parentCell || apActor->IsDeleted() ||
        Engine::GraphModel(*apActor) != aEntry.model || apActor->GetHandle().handle.iBits != aEntry.binding.handle)
        return false;
    const void* manager{};
    if (apActor->GraphKey(0, &manager) != aEntry.graph || manager != aEntry.manager)
        return false;
    const auto now = Read(aEntry.binding.key);
    return now && now->identity == apActor && now->model == aEntry.model && now->graph == aEntry.graph &&
           now->manager == manager && now->binding.handle == aEntry.binding.handle;
}

Location Pairs::Position(const Actor& aActor)
{
    const auto* process = aActor.currentProcess;
    const auto* controller = process && process->middleProcess ? process->middleProcess->charController : nullptr;
    const auto& p = aActor.position;
    return {aActor.parentCell ? SubjectId{aActor.parentCell->formID} : SubjectId{},
            p.x, p.y, p.z, aActor.rotation.z, aActor.rotation.x,
            controller && controller->state == bhkCharacterController::kOnGround,
            aActor.CapsuleCollides(), aActor.LiesInRagdoll()};
}

void Pairs::Place(Actor& aActor, const Location& aPlace)
{
    ENGINE_FUNCTION(pitch, 19787);
    ENGINE_FUNCTION(yaw, 19789);
    pitch(&aActor, aPlace.pitch);
    yaw(&aActor, aPlace.yaw);
    aActor.SetPosition(NiPoint3(glm::vec3(aPlace.x, aPlace.y, aPlace.z)), true);
}

std::optional<PairEligibility> Pairs::Eligibility(ActorLife aBody) const
{
    const auto row = Read(aBody);
    if (!row)
        return {};
    const auto& binding = row->binding;
    const Reference ref(binding.handle, row->identity, binding.key.form);
    auto* actor = ref.Get();
    if (!Current(*row, actor))
        return {};
    return Facts(*row, *actor);
}

PairEligibility Pairs::Facts(const Entry& aEntry, const Actor& aActor)
{
    const auto& binding = aEntry.binding;
    return {binding.key, binding.player, binding.copy, aActor.IsDead(),
            (aActor.flags1 & Actor::kProcessMe) != 0, aActor.IsPlayerSummon()};
}

bool Pairs::Ready(const Entry& aEntry, Actor& aActor, const std::string& aEvent) const
{
    if (aEvent.empty() || aEvent.find('\0') != std::string::npos || !aActor.currentProcess ||
        !EngineVirtual(aActor.animationGraphHolder).IsReady())
        return false;

    // Repeat the read-only clip lookup from 32782, without adding a participant.
    return WithGraphReference<BSAnimationGraphManager>(
        [&](auto** out) { return EngineVirtual(aActor.animationGraphHolder).GetBSAnimationGraph(out); },
        [&](auto* manager) {
            if (manager != aEntry.manager)
                return false;
            ENGINE_FUNCTION(find, 32818);
            ENGINE_FUNCTION(release, 68175);
            const BSFixedString event(aEvent.c_str());
            SynchronizedClips clips;
            SynchronizedClipQuery query{&event, &clips};
            auto* input = &query;
            find(manager, &input);
            const bool found = clips.data && clips.size && clips.data[0].generator;
            if (clips.data)
                release(&clips);
            return found;
        });
}

std::optional<PairActor> Pairs::ObserveActor(ActorLife aBody, const std::string& aEvent) const
{
    const auto row = Read(aBody);
    if (!row)
        return {};
    const auto& key = row->binding.key;
    const Reference ref(row->binding.handle, row->identity, key.form);
    auto* actor = ref.Get();
    if (!Current(*row, actor))
        return {};
    PairActor seen{key, Position(*actor)};
    seen.player = row->binding.player;
    seen.dead = actor->IsDead();
    seen.knockedDown = actor->actorState.IsKnockedDown();
    seen.ragdoll = actor->IsInRagdollState();
    seen.killFlag = actor->IsInKillMove();
    seen.random = actor->GetGraphRandom();
    if (actor == PlayerCharacter::Get())
    {
        if (const auto* controls = BSInputEnableManager::Get())
            seen.controls = controls->enabledControls;
        if (const auto* camera = PlayerCamera::Get(); camera && camera->state)
            seen.camera = camera->state->id;
    }
    seen.instance = Membership(*row, *actor);
    if (!seen.instance && !seen.dead && !seen.killFlag)
        seen.hasClip = Ready(*row, *actor, aEvent);
    const auto latest = Read(key);
    if (!latest)
        return {};
    seen.clipDeath = latest->clipDeath;
    seen.struck = seen.instance && latest->scene && latest->scene->struck &&
                  latest->scene->pair.instance == *seen.instance;
    const auto& swing = latest->swing;
    seen.swing = swing.admitted && Read(swing.target) ? swing.id : 0;
    seen.hit = swing.hit;
    return seen;
}

PairObservation Pairs::Observe(const Attack& aAttack) const
{
    return {ObserveActor(aAttack.attacker, aAttack.selection.lead),
            ObserveActor(aAttack.victim, aAttack.selection.partner), Tick()};
}

void Pairs::AllowClipDeath(const ActorKey& aVictim, bool aAllow)
{
    std::lock_guard guard(m_lock);
    const auto it = m_actors.find(aVictim.body.actor);
    if (it != m_actors.end() && it->second.binding.key == aVictim)
        it->second.clipDeath = aAllow;
}

bool Pairs::OwnsGraph(const ActorKey& aKey) const
{
    // 63587, 63591 and 63568 run for the whole crowd. Only a matching claim
    // needs the mutable registration check (a manager may have just retired).
    const auto* reader = m_graphReader.Published();
    // A reader racing Reset can see the empty snapshot for the next world.
    if (!reader || !reader->input || !reader->input->OwnsGraph(aKey))
        return false;
    const std::lock_guard guard(m_lock);
    const auto it = m_actors.find(aKey.body.actor);
    return !m_detached && m_input == reader->input && it != m_actors.end() && it->second.binding.key == aKey;
}

bool Pairs::ClipDeathAllowed(const ActorKey& aKey) const
{
    const auto row = Read(aKey);
    return row && row->clipDeath;
}

void Pairs::SetGraphRandom(const ActorKey& aActor, uint32_t aRandom)
{
    const auto row = Read(aActor);
    if (!row)
        return;
    const Reference ref(row->binding.handle, row->identity, aActor.form);
    auto* actor = ref.Get();
    if (!Current(*row, actor) || actor->InPair())
        return;
    {
        std::lock_guard guard(m_lock);
        const auto it = m_actors.find(aActor.body.actor);
        if (it == m_actors.end() || it->second.binding.key != aActor)
            return;
        it->second.seeded = true;
    }
    actor->SetGraphRandom(aRandom);
}

bool Pairs::Protected(const TESObjectREFR* apRef) const
{
    if (apRef && apRef->formType == Actor::Type)
        if (const auto row = Identify(static_cast<const Actor*>(apRef)))
            return row->input->Protected(row->binding.key.body);
    return false;
}
} // namespace Coop::Native
