#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
#include <Forms/TESObjectCELL.h>
#include <Havok/bhkCollision.h>
#include <Misc/MiddleProcess.h>
#include <ScopedSet.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Pairs/Pairs.h>
#include <algorithm>

namespace Coop::Native
{
namespace
{
struct Probe
{
    uint32_t handle{};
    const void* scene{};
};
thread_local Probe* s_probe{};
struct Removal
{
    ActorKey key;
    uint32_t handle{};
    InstanceId instance{};
};
thread_local Removal* s_removing{};
} // namespace

bool Pairs::Member(BGSSynchronizedAnimationInstance* apScene, uint32_t aHandle, bool aRemoving)
{
    if (!aRemoving && s_probe && s_probe->handle == aHandle)
        s_probe->scene = apScene;
    if (aRemoving && s_removing && s_removing->handle == aHandle)
    {
        // 32809 can keep scanning after PairEnd has started another scene.
        const auto row = Read(s_removing->key);
        return row && row->scene && row->scene->address == apScene &&
               row->scene->pair.instance.id == s_removing->instance;
    }
    return true;
}

std::optional<NativeInstance> Pairs::Membership(const Entry& aEntry, const Actor& aActor) const
{
    Probe probe{aEntry.binding.handle};
    const ScopedSet scope(s_probe, &probe);
    if (!aActor.InPair())
        return {};
    const auto row = Read(aEntry.binding.key);
    if (row && row->scene && !row->scene->ended && row->scene->address == probe.scene)
        return row->scene->pair.instance;
    return NativeInstance{}; // A foreign pair blocks entry and cleanup.
}

void Pairs::Activate(BGSSynchronizedAnimationInstance* apScene)
{
    std::lock_guard guard(m_lock);
    for (auto& [id, row] : m_actors)
        if (row.scene && row.scene->address == apScene && !row.scene->ended)
            row.scene->activated = true;
}

void Pairs::Deactivate(BGSSynchronizedAnimationInstance* apScene, Engine::SignatureOf<32797>* apReal)
{
    InstanceId instance{};
    {
        std::lock_guard guard(m_lock);
        for (const auto& [id, row] : m_actors)
            if (row.scene && row.scene->address == apScene && !row.scene->ended)
            {
                instance = row.scene->pair.instance.id;
                break;
            }
    }
    apReal(apScene);
    // More than one generator can deactivate. Only the call that clears participants ends the pair.
    if (instance == InstanceId{} || apScene->participants)
        return;
    std::optional<PairEnded> end;
    std::shared_ptr<PairCallbacks> input;
    {
        std::lock_guard guard(m_lock);
        for (auto& [id, row] : m_actors)
            if (row.scene && row.scene->pair.instance.id == instance && !row.scene->ended)
            {
                row.scene->ended = true;
                row.scene->finishing = true;
                end = row.scene->pair;
                input = row.input;
            }
    }
    if (end)
        input->Ended(*end);
}

bool Pairs::ContactRaised(const BSRagdollContactListener* apListener, const hkpContactPointEvent* apEvent, bool aBefore,
                          bool aAfter)
{
    if (apListener->count <= 0 || !apListener->watched)
        return false;
    const auto* last = apListener->watched + apListener->count;
    for (const auto* body : apEvent->bodies)
    {
        if (!body || std::find(apListener->watched, last, body) == last)
            continue;
        auto* ref = ReferenceOf(*body);
        if (!ref || ref->formType != Actor::Type)
            continue;
        const auto row = Identify(static_cast<Actor*>(ref));
        if (!row || !row->scene || row->scene->ended)
            continue;
        const auto& scene = *row->scene;
        const auto& instance = scene.pair.instance;
        const auto lead = Read(instance.actors.attacker);
        if (!lead || !lead->scene || lead->scene->ended || lead->scene->pair.instance != instance)
            continue;
        const Contact contact{instance, row->binding.key, aBefore, aAfter};
        if (row->input->Suppress(contact))
            return true;
    }
    return false;
}

void Pairs::RestrictPlayer(const NativeInstance& aInstance)
{
    // 32808 is Skyrim's controls/menu/save gate. The actual instance owns those restrictions.
    const auto row = Read(aInstance.actors.victim);
    if (!row || !row->scene || row->scene->ended || row->scene->pair.instance != aInstance ||
        row->identity != PlayerCharacter::Get() || !row->recovery)
        return;
    const Reference ref(row->binding.handle, row->identity, row->binding.key.form);
    auto* actor = ref.Get();
    if (!Current(*row, actor) || Membership(*row, *actor) != aInstance || !actor->IsInKillMove())
        return;
    auto* camera = PlayerCamera::Get();
    if (camera && PairCallbacks::LeavesFirstPerson({camera->cameraTarget == row->recovery->target,
                                                    camera->IsFirstPerson()}))
        camera->ForceThirdPerson();
}

bool Pairs::Detached(const Entry& aEntry, Actor* apActor, InstanceId aInstance) const
{
    if (!Current(aEntry, apActor) || apActor->InPair())
        return false;
    const auto now = Read(aEntry.binding.key);
    if (!now || (!now->recovery && !now->seeded))
        return false;
    if (!now->scene)
        return !aEntry.scene;
    return now->scene->ended && aEntry.scene && now->scene->pair.instance == aEntry.scene->pair.instance &&
           (aInstance == InstanceId{} || now->scene->pair.instance.id == aInstance);
}

void Pairs::StopHalf(const ActorKey& aActor, InstanceId aInstance)
{
    const auto row = Read(aActor);
    if (!row || !row->scene || row->scene->ended || row->scene->pair.instance.id != aInstance)
        return;
    const Reference ref(row->binding.handle, row->identity, aActor.form);
    auto* actor = ref.Get();
    if (!Current(*row, actor) || Membership(*row, *actor) != row->scene->pair.instance)
        return;
    Removal removal{aActor, row->binding.handle, aInstance};
    const ScopedSet removing(s_removing, &removal);
    ENGINE_FUNCTION(end, 32809);
    POINTER_SKYRIMSE(void*, manager, 401100);
    if (*manager.Get())
        end(*manager.Get(), &row->binding.handle);
    // Restore re-reads both actors. 32809 can end both and synchronously start a replacement.
}

void Pairs::Restore(const PairActor& aBefore, InstanceId aInstance, bool aRestorePosition)
{
    const auto& key = aBefore.key;
    const auto row = Read(key);
    if (!row)
        return;
    const Reference ref(row->binding.handle, row->identity, key.form);
    auto* actor = ref.Get();
    const auto detached = [&] { return Detached(*row, actor, aInstance); };
    if (!detached())
        return;
    // Each undo can replace the scene. Recheck the binding and sample only this step's native state.
    PlayerCamera* camera{};
    const auto undoes = [&](RestoreStep aStep) {
        RestoreFacts facts;
        facts.prepared = row->recovery.has_value();
        facts.seeded = row->seeded;
        facts.scene = row->scene.has_value();
        facts.killedBefore = aBefore.killFlag;
        facts.firstPersonBefore = row->recovery && row->recovery->camera;
        facts.failed = aRestorePosition;
        if (!facts.Inspect(aStep))
            return false;
        if (aStep == RestoreStep::Clip)
            facts.inClip = actor->InPairClip();
        if (!detached())
            return false;
        if (aStep == RestoreStep::KillMove)
            facts.killMove = actor->IsInKillMove();
        if (aStep == RestoreStep::Killer && row->recovery)
        {
            facts.killerAssigned = actor->killerHandle == row->recovery->assigned;
            facts.dead = actor->IsDead();
        }
        if (aStep == RestoreStep::Camera && row->recovery)
        {
            facts.player = actor == PlayerCharacter::Get();
            facts.dead = actor->IsDead();
            camera = PlayerCamera::Get();
            if (camera && camera->state)
                facts.camera = {camera->cameraTarget == row->recovery->target,
                                camera->state->id == TESCameraState::kFirstPerson,
                                camera->state->id == TESCameraState::kThirdPerson};
        }
        if (aStep == RestoreStep::Position)
        {
            facts.dead = actor->IsDead();
            facts.sameCell = SubjectId{actor->parentCell->formID} == aBefore.place.cell;
        }
        return PairCallbacks::Undoes(aStep, facts);
    };
    if (undoes(RestoreStep::Clip))
        actor->StopPairClip();
    if (undoes(RestoreStep::Random))
        actor->SetGraphRandom(aBefore.random);
    if (undoes(RestoreStep::KillMove))
    {
        // 38614 also queues a kill. Undo only the changes made by 38613.
        const bool drop = HoldOf(*row, *actor, false) == HoldRelease::Drop;
        actor->flags2 &= ~SkyrimRuntime::InKillMove;
        if (drop)
        {
            ENGINE_FUNCTION(release, 38618);
            release(actor, false);
        }
    }
    if (undoes(RestoreStep::Killer) && row->recovery)
        actor->killerHandle = row->recovery->killer;
    if (undoes(RestoreStep::Camera) && camera)
        camera->ForceFirstPerson();
    if (undoes(RestoreStep::Position))
        Place(*actor, aBefore.place);
    if (!detached())
        return;
    std::lock_guard guard(m_lock);
    const auto it = m_actors.find(key.body.actor);
    if (it != m_actors.end() && it->second.binding.key == key)
    {
        it->second.recovery.reset();
        it->second.seeded = false;
        if (aRestorePosition)
            it->second.scene.reset();
    }
}
} // namespace Coop::Native
