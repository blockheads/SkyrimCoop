#include <Actor.h>
#include <Havok/Ragdoll.h>
#include <PlayerCharacter.h>
#include <adapters/Physics/Simulation.h>
#include <algorithm>

namespace Coop::Native
{
WorkerView<Simulation::Jobs>::Snapshot Simulation::Active() const
{
    if (!m_enabled.load(std::memory_order_relaxed))
        return {};
    const auto jobs = m_jobs.Read();
    return jobs && jobs->events && m_canAct() ? jobs : nullptr;
}

void Simulation::Detach()
{
    m_enabled = false;
    m_jobs.Detach();
}

void Simulation::Change(const TESForm* apForm, uint32_t aFlags) const
{
    const bool placed = (aFlags & TESObjectREFR::CHANGE_REFR_MOVE) != 0;
    if ((!placed && !(aFlags & TESObjectREFR::CHANGE_REFR_HAVOK_MOVE)) || !apForm ||
        apForm->formType != FormType::Reference)
        return;
    if (const auto jobs = Active())
    {
        jobs->events->changed.Post(apForm->formID);
        if (placed)
            jobs->events->placed.Post(apForm->formID);
    }
}

void Simulation::Motion(const SetMotionTypeFunctor* apFunctor) const
{
    const auto jobs = Active();
    if (!jobs || !apFunctor)
        return;
    const auto id = TESObjectREFR::FormIdByHandle(apFunctor->reference);
    auto* object = id ? TESForm::GetById(id) : nullptr;
    if (object && object->formType == FormType::Reference && static_cast<TESObjectREFR*>(object)->GetNiNode())
        jobs->events->settings.Post({SubjectId{id}, apFunctor->motionType, apFunctor->allowActivate});
}

namespace
{
bool Nonzero(const float* apImpulse)
{
    return apImpulse && (apImpulse[0] != 0 || apImpulse[1] != 0 || apImpulse[2] != 0);
}
} // namespace

void Simulation::Interaction(const void* apListener, const InteractionEvent* apEvent, InteractionResult* apResult) const
{
    const auto jobs = Active();
    if (!jobs || !apListener || !apEvent || !apEvent->body || !apResult || !Nonzero(apResult->objectImpulse))
        return;
    const auto* controller = InteractionController(apListener);
    if (jobs->controllers.contains(controller))
        std::ranges::fill(apResult->objectImpulse, 0.f);
    else if (jobs->local == controller)
        if (const auto* object = ReferenceOf(*apEvent->body))
            jobs->events->pushes.Post({object->formID, apEvent->body});
}

bool Simulation::Impulse(const Actor* apSwinger, const hkpRigidBody* apBody, const float* apImpulse) const
{
    const auto jobs = Active();
    if (!jobs || !apSwinger || !apBody || !Nonzero(apImpulse))
        return false;
    if (apSwinger == PlayerCharacter::Get())
        if (const auto* object = ReferenceOf(*apBody))
            jobs->events->pushes.Post({object->formID, apBody});
    return jobs->copies.contains(apSwinger);
}

std::optional<bool> Simulation::Collision(uint32_t aFirst, uint32_t aSecond) const
{
    // The overwhelmingly common query stays free of any shared pointer or lock.
    if ((aFirst >> 16) < BodyGroups::kMovingFirst && (aSecond >> 16) < BodyGroups::kMovingFirst)
        return {};
    const auto meet = BodyGroups::Decide(aFirst, aSecond);
    if (meet == BodyGroups::Meet::kEngine || !m_enabled.load(std::memory_order_relaxed) || !m_canAct())
        return {};
    return meet == BodyGroups::Meet::kCollide;
}

bool Simulation::Hold(const Actor* apActor) const
{
    const auto jobs = Active();
    if (!jobs || !jobs->lying.contains(apActor) || apActor->IsDead())
        return false;
    const auto state = apActor->actorState.GetKnockState();
    return state == 1 || state == 3;
}

void Simulation::Driven(const hkbRagdollDriver* apDriver) const
{
    const auto jobs = Active();
    const auto* group = apDriver ? apDriver->ragdoll : nullptr;
    if (!jobs || !group || !group->rigidBodies || group->rigidBodyCount <= 0)
        return;
    // A graph holder can be a weapon or null. Match the instance's ordered live
    // bodies directly. No cached pointer is dereferenced on an animation worker.
    const auto found = jobs->drives.find(group->rigidBodies[0]);
    if (found == jobs->drives.end())
        return;
    const auto& drive = found->second;
    if (drive.bones.size() != static_cast<size_t>(group->rigidBodyCount))
        return;
    for (size_t i = 0; i < drive.bones.size(); ++i)
    {
        const auto* body = group->rigidBodies[i];
        if (!body || body != drive.bones[i] || !body->userData || !body->IsDynamic() || !WorldOf(*body))
            return;
    }
    for (size_t i = 0; i < drive.bones.size(); ++i)
    {
        const auto& v = drive.velocities[i];
        SteerBody(*group->rigidBodies[i]->userData, {v.linear.x, v.linear.y, v.linear.z},
                  {v.angular.x, v.angular.y, v.angular.z});
    }
}
} // namespace Coop::Native
