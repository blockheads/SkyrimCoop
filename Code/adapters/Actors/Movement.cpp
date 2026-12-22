#include <AI/AIProcess.h>
#include <AI/AITimer.h>
#include <BSTimer.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESPackage.h>
#include <Forms/TESRace.h>
#include <Functions/Actor.h>
#include <Functions/Forms.h>
#include <Functions/References.h>
#include <Havok/Ragdoll.h>
#include <Havok/Raycast.h>
#include <Havok/bhkCharacterController.h>
#include <Misc/MiddleProcess.h>
#include <PlayerCharacter.h>
#include <ScopedSet.h>
#include <TES.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/World/Loaded.h>
#include <algorithm>
#include <cmath>
#include <core/ProfileTypes.h>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
namespace
{
CellName NameOf(const TESObjectCELL& aCell)
{
    CellName name{aCell.formID, aCell.worldspace ? aCell.worldspace->formID : 0};
    if (int32_t x{}, y{}; aCell.worldspace && aCell.GetGrid(x, y))
        name.grid = Grid{x, y};
    return name;
}
} // namespace

SubjectId CellKey(const TESObjectCELL& aCell)
{
    return NameCell(NameOf(aCell));
}

SubjectId PlaceKey(const TESObjectCELL& aCell, float aX, float aY)
{
    auto* world = aCell.worldspace;
    const bool sky = world && world->skyCell == &aCell;
    std::optional<CellName> under;
    // The sky cell's own grid is never set: name the cell under the body (a lookup, never a load).
    if (const auto grid = sky ? GridOf(aX, aY) : std::nullopt)
        if (const auto* cell = world->FindCellAt(grid->x, grid->y))
            under = NameOf(*cell);
    return NamePlace(NameOf(aCell), sky, under ? &*under : nullptr, aX, aY);
}

SubjectId PlaceKey(const TESObjectREFR& aRef)
{
    return aRef.parentCell ? PlaceKey(*aRef.parentCell, aRef.position.x, aRef.position.y) : SubjectId{};
}

uint32_t CellOf(const TESObjectREFR& aRef)
{
    return aRef.parentCell ? aRef.parentCell->formID : 0;
}

namespace
{
TESObjectCELL* CopyDestination(SubjectId aTarget)
{
    if (aTarget < SubjectId{0xff000000})
    {
        auto* cell = TESForm::GetById(static_cast<uint32_t>(aTarget));
        return cell && !cell->IsDeleted() && cell->formType == FormType::Cell ? static_cast<TESObjectCELL*>(cell)
                                                                              : nullptr;
    }
    // Never load a cell from a peer's number. Let the local grid reach the destination.
    if (const auto* tes = TES::Get(); tes && aTarget > SubjectId{UINT32_MAX})
        for (auto* cell : tes->AttachedCells())
            if (cell->IsFullyLoaded() && !cell->IsDeleted() && CellKey(*cell) == aTarget)
                return cell;
    return nullptr;
}

Location Position(const Actor& aActor)
{
    const auto* process = aActor.currentProcess;
    const auto* controller = process && process->middleProcess ? process->middleProcess->charController : nullptr;
    const auto& p = aActor.position;
    return {PlaceKey(aActor),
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

PlayerCharacter* ReadyPlayer()
{
    auto* player = PlayerCharacter::Get();
    if (!player || player->queuedTarget.Valid || !player->parentCell || !player->parentCell->IsFullyLoaded() ||
        !player->GetNiNode())
        return nullptr;
    return player;
}

TESObjectCELL* AttachedDestination(const TESObjectCELL& aHere, const Location& aTarget, uint32_t aSpace = 0)
{
    const auto* world = TES::Get();
    if (!world)
        return nullptr;
    for (auto* cell : world->AttachedCells())
    {
        if ((!aSpace && CellKey(*cell) != aTarget.cell) || cell->IsDeleted() || !cell->IsFullyLoaded())
            continue;
        if (aSpace && (!cell->worldspace || cell->worldspace->formID != aSpace || cell->IsInterior()))
            continue;
        if (aHere.IsInterior() || cell->IsInterior())
            return cell == &aHere ? cell : nullptr;
        int32_t x{}, y{};
        if (cell->worldspace && cell->worldspace == aHere.worldspace && cell->GetGrid(x, y) &&
            std::floor(aTarget.x / 4096.f) == static_cast<float>(x) &&
            std::floor(aTarget.y / 4096.f) == static_cast<float>(y))
            return cell;
    }
    return nullptr;
}
} // namespace

TESObjectCELL* ActorCopies::ArrivalCell(const Location& aSpot, uint32_t aSpace)
{
    const auto* player = ReadyPlayer();
    return player ? AttachedDestination(*player->parentCell, aSpot, aSpace) : nullptr;
}

PlacementPort::Result ActorCopies::PlacePlayer(const Location& aTarget)
{
    auto* player = ReadyPlayer();
    if (!player)
        return PlacementPort::Result::Busy;
    auto* cell = AttachedDestination(*player->parentCell, aTarget);
    if (!cell || player->GetRiddenMount())
        return PlacementPort::Result::Unavailable;
    Turn(*player, aTarget);
    // 37309 warps the controller. Across exterior cells 56626 queues player travel (player-travel.md).
    if (cell == player->parentCell)
        player->SetPosition(Point(aTarget), true);
    else
        player->MoveTo(cell, Point(aTarget));
    return PlacementPort::Result::Issued;
}

std::optional<Location> ActorCopies::ReadPlayerPlace() const
{
    if (const auto* player = ReadyPlayer())
        return Position(*player);
    return {};
}

float ActorCopies::FrameSeconds() const
{
    const auto* timer = BSTimer::Get();
    return timer ? timer->RealTimeDelta : 0.f;
}

std::optional<Location> ActorCopies::ReadLocation(const ActorSource& aSource) const
{
    if (!InWorld())
        return {};
    const Reference ref(aSource);
    auto* actor = ref.Get();
    if (!actor || !actor->parentCell || (!aSource.handle && !actor->GetNiNode()))
        return {};
    return Position(*actor);
}

void ActorCopies::TrackHorses(std::span<const ActorSource> aHorses, const std::map<SubjectId, RegisteredActor>& aActors)
{
    bool changed =
        std::erase_if(m_horses, [&](const auto& aRow) {
            return std::ranges::find(aHorses, aRow.second.entry.key.body, &ActorSource::body) == aHorses.end();
        }) != 0;
    for (const auto& source : aHorses)
    {
        const auto& actor = aActors.at(source.body.actor);
        auto& horse = m_horses[source.body.actor];
        const bool driven = source.playback != PlayerId{};
        auto& entry = horse.entry;
        if (entry.key == actor.key && entry.handle == actor.handle && entry.body.identity == actor.identity &&
            horse.driven == driven)
            continue;
        entry.key = actor.key;
        entry.handle = actor.handle;
        entry.body.identity = actor.identity;
        entry.body.form = actor.key.form;
        entry.body.goal.reset();
        entry.kind = CopyKind::Placed;
        horse.driven = driven;
        changed = true;
    }
    if (changed)
        Publish();
}

const ActorCopies::Body* ActorCopies::JobView::Driven(const Actor* apActor) const
{
    for (const auto& horse : driven)
        if (horse.Matches(apActor))
            return &horse;
    return nullptr;
}

const ActorCopies::Body* ActorCopies::JobView::MovementBody(const Actor* apActor) const
{
    if (const auto* copy = Find(apActor))
        return copy;
    return Driven(apActor);
}

ActorCopies::Simulation ActorCopies::ReadSimulation(const Actor* apActor) const
{
    // A publication can change between lookups. Take the registration and the
    // remote driver's claim from the same view before allowing either actor job.
    const auto* jobs = m_jobs.Published();
    if (!jobs || !apActor)
        return {};
    const auto* body = jobs->Find(apActor);
    const auto mode = m_chooseMode(jobs->guest, apActor->formID == 0x14, body != nullptr);
    return {mode, jobs->Driven(apActor) != nullptr, body ? std::optional{body->key} : std::nullopt};
}

std::optional<float> ActorCopies::GroundUnder(const ActorKey& aKey, const Location& aAt) const
{
    const auto it = m_entries.find(aKey.body.actor);
    const auto horse = m_horses.find(aKey.body.actor);
    if (it == m_entries.end() && horse == m_horses.end())
        return {};
    const auto& entry = it != m_entries.end() ? it->second : horse->second.entry;
    const auto ref = entry.Resolve();
    const auto* actor = entry.key == aKey ? ref.Get() : nullptr;
    const auto* process = actor ? actor->currentProcess : nullptr;
    const auto* controller = process && process->middleProcess ? process->middleProcess->charController : nullptr;
    if (!controller)
        return {};
    // The capsule's ends lie half its height (Havok units) from its centre along the yaw.
    constexpr float kGameUnits = 69.99125f, kAbove = 64.f, kBelow = 300.f, kWalkable = 0.5f;
    const float reach = controller->height * kGameUnits / 2.f;
    std::optional<float> ground;
    for (const float along : {-reach, 0.f, reach})
    {
        const float x = aAt.x + std::sin(aAt.yaw) * along, y = aAt.y + std::cos(aAt.yaw) * along;
        for (float from = aAt.z + kAbove; from > aAt.z - kBelow;)
        {
            const float top[3]{x, y, from}, bottom[3]{x, y, aAt.z - kBelow};
            const auto hit = GameRaycast::CastRay(top, bottom);
            if (!hit || !hit->Hit)
                break;
            const auto* form = hit->Reference ? TESForm::GetById(hit->Reference) : nullptr;
            if (!form || form->formType != Actor::Type)
            {
                if (hit->Normal[2] > kWalkable)
                    ground = std::max(ground.value_or(hit->Point[2]), hit->Point[2]);
                break;
            }
            from = hit->Point[2] - 2.f;
        }
    }
    return ground;
}

std::optional<Controller> ActorCopies::ObserveController(WorldId aWorld, ActorLife aBody) const
{
    const auto it = m_entries.find(aBody.actor);
    const auto horse = m_horses.find(aBody.actor);
    if (it == m_entries.end() && horse == m_horses.end())
        return {};
    const auto& entry = it != m_entries.end() ? it->second : horse->second.entry;
    if (entry.key.world != aWorld || entry.key.body != aBody)
        return {};
    const auto ref = entry.Resolve();
    if (const auto* actor = ref.Get())
    {
        if (actor->parentCell)
        {
            const auto& goal = entry.body.goal;
            const auto* process = actor->currentProcess;
            return Controller{entry.key, Position(*actor), goal && goal->ride && goal->ride->earlyClimb.load(),
                              actor->actorState.GetKnockState() != 0,
                              process && process->middleProcess && process->middleProcess->charController};
        }
        // 19468 can leave a persistent reference between exterior cells.
        if (entry.kind == CopyKind::Placed && actor->IsPersistent())
            return Controller{entry.key, {{}, actor->position.x, actor->position.y, actor->position.z}, false, false, false};
    }
    return {};
}

bool ActorCopies::PlaceFallen(const FallenActor& aActor, const Location& aPlace)
{
    if (!InWorld())
        return false;
    const auto* source = std::get_if<ActorSource>(&aActor);
    const auto ref = source ? Reference(*source) : Resolve(std::get<ActorKey>(aActor));
    auto* actor = ref.Get();
    if (!actor || !actor->parentCell || !actor->IsDead() || actor->IsInKillMove())
        return false;
    if (PlaceKey(*actor) != aPlace.cell)
    {
        // Only remote player copies follow the trip here. The local player travels through 40438.
        // As for a living copy, moving the reference can be required to load its model.
        const auto* entry = source ? nullptr : Find(std::get<ActorKey>(aActor));
        if (entry && entry->kind == CopyKind::Player)
            if (auto* cell = CopyDestination(aPlace.cell); cell && cell->IsFullyLoaded())
                actor->MoveTo(cell, Point(aPlace));
        return false; // Resolve the new cell, model and ragdoll on a later frame.
    }
    if (!actor->GetNiNode() || !actor->LiesInRagdoll())
        return false;
    const auto& at = actor->position;
    const glm::vec3 shift{aPlace.x - at.x, aPlace.y - at.y, aPlace.z - at.z};
    if (glm::dot(shift, shift) < 0.25f)
        return true;
    if (!TranslateRagdoll(RagdollBodiesOf(*actor), shift))
        return false;
    // 37309 alone only places the reference, its node and optionally the controller.
    actor->SetPosition(Point(aPlace), false);
    return true;
}

void ActorCopies::Place(const ActorKey& aKey, const Location& aPlace, bool aArrival)
{
    auto* entry = Find(aKey);
    if (const auto horse = m_horses.find(aKey.body.actor); horse != m_horses.end() && horse->second.entry.key == aKey)
        entry = &horse->second.entry;
    if (!entry)
        return;
    if (entry->body.goal)
    {
        if (const auto& ride = entry->body.goal->ride; ride && ride->earlyClimb.load())
            spdlog::debug("Horse {:08X} stepped up before its driver, restoring capsule", aKey.form);
        entry->body.goal.reset();
        Publish();
    }
    const auto ref = entry->Resolve();
    auto* actor = ref.Get();
    if (!actor || (!actor->parentCell && (entry->kind != CopyKind::Placed || !actor->IsPersistent())))
        return;
    auto* cell = actor->parentCell && PlaceKey(*actor) == aPlace.cell ? actor->parentCell
                                                                                 : CopyDestination(aPlace.cell);
    if (!cell)
        return;
    // A persistent copy can land on another player again on every trip.
    if (SharesSpot(*entry) && (!entry->placed || aArrival))
    {
        entry->placed = true;
        RefreshOverlaps(aKey.registration, &aPlace);
    }
    // Over an outdoor border Skyrim changes the cell itself (37352). MoveTo there takes a rider off its horse.
    const bool carried = !aArrival && actor->GetNiNode() && Borders(PlaceKey(*actor), aPlace.cell);
    if (actor->parentCell != cell && !carried)
    {
        // MoveTo can delete the actor. The next frame resolves its handle again.
        actor->MoveTo(cell, Point(aPlace));
        return;
    }
    Turn(*actor, aPlace);
    // Skyrim turns it on again itself, once the copy is out of its seat (37507, 39912).
    if (!aPlace.collides)
        actor->StopCapsuleCollision();
    actor->SetPosition(Point(aPlace), true);
}

bool ActorCopies::Holds(SubjectId aCell) const
{
    const auto* cell = CopyDestination(aCell);
    return cell && cell->IsValid();
}

bool ActorCopies::Borders(SubjectId aFrom, SubjectId aTo) const
{
    if (aFrom == aTo)
        return false;
    const auto* from = CopyDestination(aFrom);
    const auto* to = CopyDestination(aTo);
    int32_t x{}, y{}, u{}, v{};
    return from && to && from->IsFullyLoaded() && to->IsFullyLoaded() && !from->IsInterior() && !to->IsInterior() &&
           from->worldspace && from->worldspace == to->worldspace && from->GetGrid(x, y) && to->GetGrid(u, v) &&
           std::abs(x - u) <= 1 && std::abs(y - v) <= 1;
}

bool ActorCopies::Indoors(SubjectId aFrom, SubjectId aTo) const
{
    // An unload keeps the cell's form (13721), so this also answers for a guest's cells far from here.
    const auto inside = [](SubjectId aCell) {
        const auto* cell = CopyDestination(aCell);
        return cell && cell->IsInterior();
    };
    return aFrom != aTo && (inside(aFrom) || inside(aTo));
}

void ActorCopies::SetDriveTargets(std::span<const DriveTarget> aTargets)
{
    bool changed{};
    const auto follow = [&](Entry& entry) {
        std::optional<StepGoal> goal;
        auto& current = entry.body.goal;
        const auto target = std::ranges::lower_bound(aTargets, entry.key.body.actor, {},
                                                     [](const DriveTarget& aGoal) { return aGoal.key.body.actor; });
        if (target != aTargets.end() && target->key == entry.key)
        {
            const auto ref = entry.Resolve();
            if (auto* actor = ref.Get())
            {
                entry.placed = true;
                goal = StepGoal{target->place, {}, target->slides, target->shortStep, target->stoppedRide};
                if (target->hasDriver)
                    goal->ride = current && current->ride ? current->ride : std::make_shared<RideStep>();
                if (actor->rotation.z != target->place.yaw || actor->rotation.x != target->place.pitch)
                    Turn(*actor, target->place);
            }
        }
        if (current != goal)
        {
            current = std::move(goal);
            changed = true;
        }
    };
    for (auto& [id, entry] : m_entries)
        follow(entry);
    for (auto& [id, horse] : m_horses)
        if (horse.driven)
            follow(horse.entry);
    if (changed)
        Publish();
    // A stationary player's controller can be rebuilt between frames.
    RefreshOverlaps();
}

bool ActorCopies::FootHeight(Actor* apActor, const NiPoint3& aPosition) const
{
    static thread_local bool writing{};
    if (writing)
        return false;
    const auto jobs = m_jobs.Pin();
    const auto* body = jobs ? jobs->MovementBody(apActor) : nullptr;
    if (!body || !body->goal || !apActor->parentCell || body->goal->place.cell != PlaceKey(*apActor) ||
        apActor->actorState.GetKnockState() || apActor->actorState.GetSitSleepState() || apActor->IsInKillMove() ||
        apActor->IsDead())
        return false;
    auto at = aPosition;
    const auto& goal = *body->goal;
    const auto result = StepHeight(at.x, at.y, at.z, goal.place, goal.ride != nullptr, goal.stoppedRide);
    at.z = result.height;
    if (at.z == aPosition.z)
        return false;
    // 37998 still needs the landing flag. Never move the capsule from its own physics callback.
    if (result.earlyClimb)
        goal.ride->earlyClimb.store(true);
    const Profile::ActorCalls::Measure timer(Profile::ActorCalls::heightCorrection);
    const ScopedSet guard(writing, true);
    apActor->SetPosition(at, false);
    return true;
}

// Called in Skyrim's movement job. Actor::Move takes a displacement in local coordinates.
bool ActorCopies::Step(Actor* apActor, float aDelta, bool (*aPaired)(const ActorKey&)) const
{
    const auto jobs = m_jobs.Pin();
    if (!jobs)
        return false;
    if (const auto* entry = jobs->MovementBody(apActor))
    {
        const auto& body = *entry;
        if (KeepsToClip(aPaired(body.key), body.goal && body.goal->slides))
            return false;
        // An airborne horse is placed directly. Only FootHeight needs that target.
        if (!body.goal || !body.goal->place.grounded || aDelta <= 0)
            return true;
        const auto& goal = body.goal->place;
        // A native door or reattachment can move an actor between publication and the job.
        if (!apActor->parentCell || PlaceKey(*apActor) != goal.cell)
            return true;
        const auto* process = apActor->currentProcess;
        if (!process || !process->middleProcess || !process->middleProcess->charController ||
            !apActor->parentCell->IsFullyLoaded())
        {
            apActor->SetPosition(Point(goal), true);
            return true;
        }
        const auto& at = apActor->position;
        const float dx = goal.x - at.x;
        const float dy = goal.y - at.y;
        const float dz = goal.z - at.z;
        const auto local = CopyTranslation(dx, dy, dz, apActor->rotation.z, body.goal->shortStep);
        apActor->Move(aDelta, NiPoint3(glm::vec3(local.x, local.y, local.z)));
        return true;
    }
    return false;
}

// A low-process actor with no package may get only the package check. Install
// the inert package as 37402 does. An unfilled procedure type is an invalid index.
void ActorCopies::KeepIdlePackage(Actor& aActor, const ActorKey& aExpected) const
{
    const auto jobs = m_jobs.Pin();
    const auto* body = jobs ? jobs->Find(&aActor) : nullptr;
    if (!body || body->key != aExpected || jobs->Driven(&aActor) || !aActor.currentProcess)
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
        if (aActor.currentProcess && aActor.currentProcess->currentPackage.package == package)
            body->idle->store(package);
    }
}

// The engine can put the same package every frame. Log it when it changes.
void ActorCopies::LogRefusedPackage(const Actor& aActor, const TESPackage& aPackage) const
{
    const auto jobs = m_jobs.Pin();
    const auto* body = jobs ? jobs->Find(&aActor) : nullptr;
    if (body && body->refused->exchange(aPackage.formID) != aPackage.formID)
        spdlog::info("Copy {:X} keeps its idle package, not {:X}", aActor.formID, aPackage.formID);
}

// Character::UpdateAI also owns cell attachment, voice and flags. Keep those updates on
// a copy while the owner's game runs its decisions (docs/re/systems/actor-ai-and-copies.md).
void Upkeep(Actor& aActor, bool aClipDeath, CopyUpkeep (*aStep)(CopyVitality, ActionNoise, float))
{
    ENGINE_FUNCTION(voice, 37752);
    ENGINE_FUNCTION(protectedFlags, 37227);
    ENGINE_FUNCTION(attachment, 37352);
    if (!(aActor.flags1 & Actor::kProcessMe) || aActor.IsDisabled())
        return;
    voice(&aActor, false);
    aActor.UpdateSoundCallback(false);
    CopyVitality seen{aActor.IsDead(), aClipDeath};
    if (seen.dead)
    {
        seen.dying = ActorState::LifeStateOf(aActor.actorState.flags1) == ActorState::kLifeDying;
        seen.lying = seen.dying && aActor.LiesInRagdoll();
        seen.paired = seen.dying && aActor.IsInKillMove();
    }
    const auto [action, noise] = aStep(seen, {aActor.iActionValue, aActor.fTimerOnAction}, FrameTimer::Seconds());
    aActor.iActionValue = noise.value;
    aActor.fTimerOnAction = noise.timer;
    if (action == CopyLifeAction::DeferKill)
        aActor.StartDeferredKill();
    else if (action == CopyLifeAction::FinishDeath)
    {
        // High AI (39637) completes the kill, including OnDeath. Only the owner
        // raises the alarm. Skyrim balances its own teammate count on each game.
        aActor.flags1 &= ~Actor::kMurderAlarm;
        ENGINE_FUNCTION(finish, 37735);
        finish(&aActor);
        return; // Listeners may have changed the actor or its process.
    }
    if (auto* process = aActor.currentProcess; process && process->processLevel == 0)
    {
        protectedFlags(&aActor);
        ENGINE_FUNCTION(lips, 39373);
        ENGINE_FUNCTION(sync, 39377);
        if (auto* data = lips(process); data && aActor.race && !(aActor.race->raceFlags & TESRace::kFaceGenHead))
            sync(process, data, &aActor);
    }
    else if (aActor.baseForm)
        attachment(&aActor);
}
} // namespace Coop::Native
