#include <Actor.h>
#include <NetImmerse/NiAVObject.h>
#include <TESObjectREFR.h>
#include <Functions/Graphics.h>
#include <Functions/References.h>
#include <Havok/bhkCollision.h>
#include <Havok/Ragdoll.h>
#include <PlayerCharacter.h>
#include <ScopedSet.h>
#include <adapters/Physics/Simulation.h>
#include <algorithm>
#include <cmath>

namespace Coop::Native
{
namespace
{
// Skyrim is copying a moved body's node to its reference (19826). What it writes is no placement.
thread_local bool t_followingNode{};
} // namespace

WorkerView<Simulation::Jobs>::Snapshot Simulation::Active() const
{
    if (!m_enabled.load(std::memory_order_relaxed))
        return {};
    const auto jobs = m_jobs.Pin();
    return jobs && jobs->events && m_canAct() ? jobs : nullptr;
}

void Simulation::Detach()
{
    m_enabled = false;
    m_jobs.Detach();
}

void Simulation::LoadStarts()
{
    std::lock_guard guard(m_unread.lock);
    m_unread.forms.clear();
}

void Simulation::Events::Push(const hkpRigidBody* apBody)
{
    if (const auto* object = ReferenceOf(*apBody))
    {
        const auto form = object->formID;
        std::lock_guard guard(lock);
        batch.pushes[apBody] = form;
    }
}

Simulation::Batch Simulation::Events::Take()
{
    std::lock_guard guard(lock);
    return std::exchange(batch, {});
}

void Simulation::Change(const TESForm* apForm, uint32_t aFlags, char aAxis) const
{
    const bool placed = (aFlags & TESObjectREFR::CHANGE_REFR_MOVE) != 0;
    if ((!placed && !(aFlags & TESObjectREFR::CHANGE_REFR_HAVOK_MOVE)) || !apForm ||
        apForm->formType != FormType::Reference)
        return;
    if (const auto jobs = Active())
    {
        std::lock_guard guard(jobs->events->lock);
        auto& event = jobs->events->batch.changed[apForm->formID];
        if (placed)
        {
            event.followed = (event.placed ? event.followed : true) && t_followingNode;
            event.placed = true;
            event.axis = aAxis;
        }
    }
    else if (t_followingNode)
    {
        std::lock_guard guard(m_unread.lock);
        m_unread.forms.insert(apForm->formID);
    }
}

void Simulation::FollowNode(bhkNiCollisionObject* apObject, uint32_t aChanged, Engine::SignatureOf<19826>* apReal) const
{
    auto* node = apObject->sceneObject;
    const NiPoint3 from = node ? node->world.translate : NiPoint3{};
    const auto* body = apObject->body ? apObject->body->referencedObject : nullptr;
    const uint32_t motion = body && body->IsDynamic() ? body->motionType : 0;
    {
        const ScopedSet following(t_followingNode, true);
        apReal(apObject, aChanged);
    }
    if (!node)
        return;
    // The reference is written from the node. Only the fall rescue inside 19826 leaves it elsewhere.
    ENGINE_FUNCTION(referenceFor3D, 19750);
    auto* object = referenceFor3D(node);
    if (!object || object->formType != FormType::Reference)
        return;
    if (motion && body->motionType == hkpRigidBody::kKeyframed && object->GetNiNode() == node)
    {
        std::lock_guard guard(m_stranded.lock);
        m_stranded.items[object->formID] = {motion, GridOf(from.x, from.y)};
    }
    const auto& at = object->position;
    const float apart = std::hypot(at.x - from.x, at.y - from.y, at.z - from.z);
    if (apart <= 0.f)
        return;
    if (const auto jobs = Active())
    {
        std::lock_guard guard(jobs->events->lock);
        auto& event = jobs->events->batch.changed[object->formID];
        event.followApart = std::max(event.followApart, apart);
    }
}

void Simulation::Motion(const SetMotionTypeFunctor* apFunctor) const
{
    if (!apFunctor)
        return;
    const auto id = TESObjectREFR::FormIdByHandle(apFunctor->reference);
    {
        std::lock_guard guard(m_stranded.lock);
        m_stranded.items.erase(id); // The script says how it moves now.
    }
    const auto jobs = Active();
    if (!jobs)
        return;
    auto* object = id ? TESForm::GetById(id) : nullptr;
    const auto* node = object && object->formType == FormType::Reference
                           ? static_cast<TESObjectREFR*>(object)->GetNiNode()
                           : nullptr;
    if (node)
    {
        const BodySetting value{SubjectId{id}, apFunctor->motionType, apFunctor->allowActivate};
        std::lock_guard guard(jobs->events->lock);
        jobs->events->batch.settings.push_back({value, reinterpret_cast<uintptr_t>(node)});
    }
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
    switch (CapsulePush(jobs->controllers.contains(controller), jobs->local == controller,
                        jobs->hand.contains(apEvent->body), jobs->supported.contains(apEvent->body)))
    {
    case PushStep::Ignore:
        std::ranges::fill(apResult->objectImpulse, 0.f);
        break;
    case PushStep::Touch:
        jobs->events->Push(apEvent->body);
        break;
    case PushStep::Native:
        break;
    }
}

bool Simulation::Impulse(const Actor* apSwinger, const hkpRigidBody* apBody, const float* apImpulse) const
{
    const auto jobs = Active();
    if (!jobs || !apSwinger || !apBody || !Nonzero(apImpulse))
        return false;
    if (jobs->supported.contains(apBody))
        return true;
    if (apSwinger == PlayerCharacter::Get())
        jobs->events->Push(apBody);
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
    return HoldKnock(apActor->actorState.GetKnockState());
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
