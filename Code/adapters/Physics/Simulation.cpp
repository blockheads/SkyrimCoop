#include <AI/AIProcess.h>
#include <Functions/Actor.h>
#include <Havok/Ragdoll.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Physics/Simulation.h>
#if COOP_TEST_HARNESS
#include <adapters/Physics/WriteObserver.h>
#endif
#include <algorithm>

namespace Coop::Native
{
namespace
{
TESObjectREFR* Resolve(uint32_t aForm, const TESObjectREFR* apIdentity, const void* apNode)
{
    auto* form = TESForm::GetById(aForm);
    if (!form || form != apIdentity || form->IsDeleted() ||
        (form->formType != FormType::Reference && form->formType != Actor::Type))
        return nullptr;
    auto* object = static_cast<TESObjectREFR*>(form);
    return object->GetNiNode() == apNode ? object : nullptr;
}

glm::vec3 Vector(BodyVector aVector)
{
    return {aVector.x, aVector.y, aVector.z};
}
} // namespace

void Simulation::Restore(const Filter& aFilter, bhkWorldObject* apIdentity)
{
    auto* object = Resolve(aFilter.form, aFilter.identity, aFilter.node);
    if (!object)
        return;
    auto parts = RigidBodiesOf(*object->GetNiNode());
    if (object->formType == Actor::Type)
    {
        const auto bones = RagdollBodiesOf(*object);
        parts.insert(parts.end(), bones.begin(), bones.end());
    }
    for (auto* part : parts)
        if (part == apIdentity && part->referencedObject == aFilter.body &&
            (part->referencedObject->CollisionFilterInfo() >> 16) == aFilter.applied)
        {
            static_cast<void>(SetBodyGroup(*part, aFilter.original));
            return;
        }
}

void Simulation::Groups(std::span<const BodyCommand> aCommands)
{
    const bool played = std::ranges::any_of(aCommands, [](const auto& aCommand) {
        return aCommand.group == BodyGroup::Played;
    });
    m_moving.clear();
    FilterMap next;
    for (const auto& command : aCommands)
    {
        if (command.group == BodyGroup::Original)
            continue;
        const auto& model = m_scene.at(command.id);
        const bool moving = command.group == BodyGroup::Moving;
        const auto assign = [&](bhkWorldObject* apPart) {
            auto* rigid = apPart ? apPart->referencedObject : nullptr;
            if (!rigid || !WorldOf(*rigid) || next.contains(apPart))
                return;
            // Sleeping another member would freeze these bodies with its island.
            m_moving.insert(apPart);
            if (moving && !BodyGroups::WritesMoving(played))
                return;
            auto original = static_cast<uint16_t>(rigid->CollisionFilterInfo() >> 16);
            const auto previous = m_filters.find(apPart);
            if (previous != m_filters.end() && previous->second.body == rigid &&
                previous->second.identity == model.identity && previous->second.node == model.node &&
                previous->second.applied == original)
            {
                if (moving == BodyGroups::IsMoving(original))
                {
                    next.insert(m_filters.extract(previous));
                    return;
                }
                original = previous->second.original;
            }
            const auto group = moving ? m_groups.Take(original) : BodyGroups::kPlayed;
            if (group == original || !SetBodyGroup(*apPart, group))
            {
                if (moving)
                    m_groups.Give(group);
                return;
            }
            next.emplace(apPart, Filter{model.form, model.identity, model.node, rigid, original, group});
        };
        for (auto* part : model.parts)
            assign(part);
        // A corpse's held equipment must stay in the same group as the bones.
        for (auto* part : model.held)
            assign(part);
    }
    for (const auto& [part, filter] : m_filters)
    {
        if (!next.contains(part))
            Restore(filter, part);
        m_groups.Give(filter.applied);
    }
    m_filters = std::move(next);
}

// The animation workers run the knock update (39896). Only this thread keeps the falls; the workers see the copies that
// must lie in the published jobs, and compare the pointer Skyrim gives them without following ours.
void Simulation::FollowFalls(std::span<const BodyCommand> aCommands, Jobs& aJobs)
{
    const auto now = GetTickCount64();
    const auto knocked = m_copies.TakeKnocked();
    std::map<BodyId, Fall> falls;
    for (const auto& [id, copy] : m_present)
    {
        const auto command = std::ranges::find(aCommands, id, &BodyCommand::id);
        const auto step = command == aCommands.end() ? KnockStep::None : command->knock;
        const bool event = std::ranges::find(knocked, ActorLife{id.subject, id.life}) != knocked.end();
        const auto fall = m_falls.find(id);
        const bool falling = fall != m_falls.end();
        if (!falling && step == KnockStep::None && !event)
            continue;
        auto* form = TESForm::GetById(copy.form);
        if (!form || form != copy.identity || form->formType != Actor::Type || form->IsDeleted())
            continue;
        auto* actor = static_cast<Actor*>(form);
        const FallFacts facts{true, actor->IsDead(), actor->actorState.GetKnockState(),
                              m_scene.contains(id), step, event, now};
        if (const auto next = FollowFall(falling ? std::optional{fall->second} : std::nullopt, facts))
        {
            falls.emplace(id, *next);
            aJobs.lying.insert(actor);
        }
    }
    m_falls = std::move(falls);
}

void Simulation::Apply(const BodyCommand& aCommand, const Model& aModel, Jobs& aJobs)
{
    auto* object = Resolve(aModel.form, aModel.identity, aModel.node);
    if (!object)
        return;
    auto* actor = object->formType == Actor::Type ? static_cast<Actor*>(object) : nullptr;
    if (actor && !actor->IsDead())
    {
        if (aCommand.knock == KnockStep::Knock && actor->currentProcess)
        {
            actor->currentProcess->KnockExplosion(actor, &actor->position, 0.f);
            return;
        }
        if (aCommand.knock == KnockStep::Rise)
        {
            ENGINE_FUNCTION(beginGetUp, 40150);
            beginGetUp(actor, false);
            return;
        }
    }
    const auto& parts = aModel.parts;
    if (parts.empty() || (!aCommand.parts.empty() && parts.size() != aCommand.parts.size()))
        return;
    if (actor && (actor->IsInKillMove() || RagdollBodiesOf(*actor) != parts))
        return;
    for (const auto* part : parts)
        if (!part || !part->referencedObject || !WorldOf(*part->referencedObject) || !part->referencedObject->IsDynamic())
            return;

    if (aCommand.supported)
        for (const auto* part : parts)
            aJobs.supported.insert(part->referencedObject);

    if (aCommand.write == BodyWrite::Steer)
    {
        if (actor)
        {
            Drive drive;
            for (const auto* part : parts)
                drive.bones.push_back(part->referencedObject);
            drive.velocities = aCommand.parts;
            aJobs.drives.emplace(parts.front()->referencedObject, std::move(drive));
        }
        else
            for (size_t i = 0; i < parts.size(); ++i)
                SteerBody(*parts[i], Vector(aCommand.parts[i].linear), Vector(aCommand.parts[i].angular));
    }
    const bool place = aCommand.write == BodyWrite::Place || aCommand.write == BodyWrite::PlaceAsleep;
    if (place)
    {
        for (size_t i = 0; i < parts.size(); ++i)
        {
            const auto& pose = aCommand.parts[i];
            const auto& q = pose.rotation;
            PlaceBody(*parts[i], Vector(pose.position), glm::normalize(glm::quat(q.w, q.x, q.y, q.z)),
                      Vector(pose.linear), Vector(pose.angular), true);
        }
        if (actor && actor->IsDead())
            actor->SetPosition(NiPoint3(glm::vec3(aCommand.root.x, aCommand.root.y, aCommand.root.z)), false);
    }
    if (aCommand.write == BodyWrite::Sleep || aCommand.write == BodyWrite::PlaceAsleep)
    {
        const auto busy = [&](const auto* apOther) { return m_moving.contains(apOther); };
        // A group's own joints push its parts as they settle (a ragdoll actor's or a container's).
        const auto own = [&](const auto* apOther) {
            return parts.size() > 1 && std::ranges::find(parts, apOther) != parts.end();
        };
        for (const auto* part : parts)
            if (part->referencedObject->IsActive())
                SleepBody(*part, &StillToSleep, busy, own);
    }
#if COOP_TEST_HARNESS
    if (const auto observe = g_bodyWriteObserver.load())
        observe(aModel.form, aCommand.write);
#endif
    if (place || aCommand.followNode)
        for (auto* collision : place ? aModel.collisions : aModel.behind)
            FollowBody(*collision);
}

void Simulation::ReleaseGrab(BodyId aId)
{
    if (!m_grabHandle || m_grabbedActor != aId)
        return;
    auto* player = PlayerCharacter::Get();
    if (player && player->grabMode == 1 && player->grabbedObject == m_grabHandle)
    {
        ENGINE_FUNCTION(releaseGrab, 40553);
        releaseGrab(player);
    }
    m_grabHandle = 0;
    m_grabbedActor = {};
}

void Simulation::Present(std::span<const BodyCommand> aCommands)
{
    if (!m_next || !m_canAct())
    {
        m_next.reset();
        return Detach();
    }
    Groups(aCommands);
    for (const auto& command : aCommands)
    {
        if (command.release)
            ReleaseGrab(command.id);
        else if (const auto it = m_scene.find(command.id); it != m_scene.end())
            Apply(command, it->second, *m_next);
    }
    FollowFalls(aCommands, *m_next);
    m_scene.clear();
    m_jobs.Publish(std::move(m_next));
    m_enabled = true;
}

void Simulation::Clear(bool aReplaced)
{
    Detach();
    m_scene.clear();
    m_present.clear();
    m_falls.clear();
    m_next.reset();
    if (!aReplaced)
    {
        ReleaseGrab(m_grabbedActor);
        for (const auto& [part, filter] : m_filters)
            Restore(filter, part);
    }
    m_grabHandle = 0;
    m_grabbedActor = {};
    m_filters.clear();
    m_groups.Clear();
    m_moving.clear();
}
} // namespace Coop::Native
