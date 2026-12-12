#include <AI/AIProcess.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESPackage.h>
#include <Functions/Actor.h>
#include <Functions/Forms.h>
#include <Functions/References.h>
#include <Havok/bhkCharacterController.h>
#include <Misc/MiddleProcess.h>
#include <PlayerCharacter.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Players/PlayerCopies.h>
#include <adapters/Players/Reference.h>
#include <cmath>

namespace Coop::Native
{
namespace
{
Location Position(const Actor& aActor)
{
    const auto* process = aActor.currentProcess;
    const auto* controller = process && process->middleProcess ? process->middleProcess->charController : nullptr;
    const auto& p = aActor.position;
    return {SubjectId{aActor.parentCell->formID},
            p.x,
            p.y,
            p.z,
            aActor.rotation.z,
            aActor.rotation.x,
            controller && controller->state == bhkCharacterController::kOnGround,
            aActor.CapsuleCollides(),
            aActor.LiesInRagdoll()};
}

void Turn(Actor& aActor, const Location& aPlace)
{
    ENGINE_FUNCTION(pitch, 19787);
    ENGINE_FUNCTION(yaw, 19789);
    pitch(&aActor, aPlace.pitch);
    yaw(&aActor, aPlace.yaw);
}

NiPoint3 Point(const Location& aTarget)
{
    return NiPoint3(glm::vec3(aTarget.x, aTarget.y, aTarget.z));
}
} // namespace

std::optional<Location> PlayerCopies::ReadLocation() const
{
    if (!InWorld())
        return {};
    return Position(*PlayerCharacter::Get());
}

std::optional<Controller> PlayerCopies::ObserveController(WorldId aWorld, ActorLife aBody) const
{
    const auto it = m_entries.find(aBody.actor);
    if (it == m_entries.end() || it->second.key.world != aWorld || it->second.key.body != aBody)
        return {};
    const auto& entry = it->second;
    const Reference ref(entry.handle, entry.body.identity, entry.key.form);
    if (const auto* actor = ref.Get(); actor && actor->parentCell)
        return Controller{entry.key, Position(*actor)};
    return {};
}

void PlayerCopies::Place(const ActorKey& aKey, const Location& aPlace)
{
    auto* entry = Find(aKey);
    if (!entry)
        return;
    if (entry->body.goal)
    {
        entry->body.goal.reset();
        Publish();
    }
    const Reference ref(entry->handle, entry->body.identity, entry->key.form);
    auto* actor = ref.Get();
    if (!actor || !actor->parentCell || !actor->IsTemporary() || static_cast<uint64_t>(aPlace.cell) > UINT32_MAX)
        return;
    auto* cell = TESForm::GetById(static_cast<uint32_t>(aPlace.cell));
    if (!cell || cell->formType != FormType::Cell)
        return;
    if (actor->parentCell != cell)
    {
        // MoveTo can delete the actor. The next frame resolves its handle again.
        actor->MoveTo(static_cast<TESObjectCELL*>(cell), Point(aPlace));
        return;
    }
    Turn(*actor, aPlace);
    if (actor->CapsuleCollides() != aPlace.collides)
        actor->SetCapsuleCollision(aPlace.collides);
    actor->SetPosition(Point(aPlace), true);
}

void PlayerCopies::Drive(const ActorKey& aKey, const Location& aTarget)
{
    auto* entry = Find(aKey);
    if (!entry)
        return;
    const Reference ref(entry->handle, entry->body.identity, entry->key.form);
    if (auto* actor = ref.Get())
    {
        if (actor->rotation.z != aTarget.yaw || actor->rotation.x != aTarget.pitch)
            Turn(*actor, aTarget);
        if (entry->body.goal != aTarget)
        {
            entry->body.goal = aTarget;
            Publish();
        }
    }
}

// Called in Skyrim's movement job. Actor::Move takes a displacement in local coordinates.
bool PlayerCopies::Step(Actor* apActor, float aDelta) const
{
    const auto jobs = m_jobs.load();
    if (!jobs)
        return false;
    for (const auto& body : *jobs)
    {
        if (!body.Matches(apActor))
            continue;
        if (!body.goal || aDelta <= 0)
            return true;
        const auto& goal = *body.goal;
        const auto* process = apActor->currentProcess;
        if (!process || !process->middleProcess || !process->middleProcess->charController || !apActor->parentCell ||
            !apActor->parentCell->IsFullyLoaded())
        {
            apActor->SetPosition(Point(goal), true);
            return true;
        }
        const auto& at = apActor->position;
        const float dx = goal.x - at.x;
        const float dy = goal.y - at.y;
        const float dz = goal.z - at.z;
        const float c = std::cos(apActor->rotation.z);
        const float s = std::sin(apActor->rotation.z);
        // A resting step still pushes nearby bodies. Tiny corrective velocities would keep them awake.
        const glm::vec3 local =
            dx * dx + dy * dy + dz * dz < 0.25f ? glm::vec3(0.f) : glm::vec3(dx * c - dy * s, dx * s + dy * c, dz);
        apActor->Move(aDelta, NiPoint3(local));
        return true;
    }
    return false;
}

// A low-process actor with no package may get only the package check. Install
// the inert package as 37402 does. An unfilled procedure type is an invalid index.
void KeepIdlePackage(Actor& aActor)
{
    if (!aActor.currentProcess)
        return;
    const auto* running = aActor.currentProcess->currentPackage.package;
    if (running && running->packType == TESPackage::kDoNothing)
        return;
    ENGINE_FUNCTION(createPackage, 29496);
    ENGINE_FUNCTION(fillProcedure, 29582);
    if (auto* package = createPackage(TESPackage::kDoNothing))
    {
        constexpr uint32_t deleteWhenDone = 4;
        package->packFlags |= deleteWhenDone;
        fillProcedure(package, nullptr);
        aActor.PutOwnerPackage(package);
    }
}

// Character::UpdateAI also owns cell attachment, voice and flags. Keep those updates on
// a player copy while the owner's game runs its decisions (docs/re/systems/actor-ai-and-copies.md).
void Upkeep(Actor& aActor)
{
    ENGINE_FUNCTION(voice, 37752);
    ENGINE_FUNCTION(protectedFlags, 37227);
    ENGINE_FUNCTION(attachment, 37352);
    if (!(aActor.flags1 & Actor::kProcessMe) || aActor.IsDisabled())
        return;
    voice(&aActor, false);
    aActor.UpdateSoundCallback(false);
    if (!aActor.IsDead())
        aActor.StartDeferredKill();
    if (aActor.currentProcess && aActor.currentProcess->processLevel == 0)
        protectedFlags(&aActor);
    else if (aActor.baseForm)
        attachment(&aActor);
}
} // namespace Coop::Native
