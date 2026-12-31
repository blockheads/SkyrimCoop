#include <AI/AIProcess.h>
#include <BSCore/BSSpinLock.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/Graphics.h>
#include <Havok/Ragdoll.h>
#include <Misc/MiddleProcess.h>
#include <NetImmerse/NiNode.h>
#include <NetImmerse/NiUpdateData.h>
#include <PlayerCharacter.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Places.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Physics/Simulation.h>
#include <adapters/World/Sites.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace Coop::Native
{
namespace
{
const void* Controller(const Actor* apActor)
{
    const auto* process = apActor ? apActor->currentProcess : nullptr;
    const auto* middle = process ? process->middleProcess : nullptr;
    return middle ? middle->charController : nullptr;
}

TESObjectREFR* Loose(SubjectId aObject)
{
    if (static_cast<uint64_t>(aObject) >> 32)
        return ResolvePlacedItem(aObject);
    auto* form = IsCreated(aObject) ? nullptr : TESForm::GetById(static_cast<uint32_t>(aObject));
    return form && form->formType == FormType::Reference ? static_cast<TESObjectREFR*>(form) : nullptr;
}

bool RagdollAwake(const Actor& aActor)
{
    const auto* first = FirstRagdollBody(aActor);
    auto* world = first ? WorldOf(*first) : nullptr;
    if (!world)
        return false;
    const BSReadLockGuard lock(world->worldLock);
    return first->IsActive();
}

bool ReadPart(const bhkWorldObject* apPart, BodyRead& aRead)
{
    const auto* body = apPart ? apPart->referencedObject : nullptr;
    auto* world = body ? WorldOf(*body) : nullptr;
    if (!world)
        return false;
    const BSReadLockGuard lock(world->worldLock);
    if (!body->IsDynamic())
        return false;
    const auto vector = [](const float* p, float aScale) -> BodyVector {
        return {p[0] * aScale, p[1] * aScale, p[2] * aScale};
    };
    const auto& r = body->rotations[1];
    const auto q = glm::normalize(glm::quat(r[3], r[0], r[1], r[2]));
    aRead.sample.parts.push_back({vector(body->translation, cHavokToGame), {q.x, q.y, q.z, q.w},
                                   vector(body->linearVelocity, cHavokToGame), vector(body->angularVelocity, 1)});
    aRead.awake |= body->IsActive();
    return true;
}

// Skyrim keeps a rotation's rows, glm its columns.
glm::quat Rotation(const NiAVObject::Transform& aFrom)
{
    glm::mat3 columns;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            columns[col][row] = aFrom.rotate[row][col];
    return glm::quat_cast(columns);
}

bool Behind(const NiAVObject* apNode, const RigidPose& aPose)
{
    if (!apNode)
        return false;
    const auto& node = apNode->world;
    const glm::vec3 gap{node.translate.x - aPose.position.x, node.translate.y - aPose.position.y,
                        node.translate.z - aPose.position.z};
    const auto& r = aPose.rotation;
    return glm::dot(gap, gap) > 0.25f || std::abs(glm::dot(Rotation(node), glm::quat(r.w, r.x, r.y, r.z))) < 0.99999f;
}

// Its 3D is on its way, or its bodies are in no Havok world yet.
bool ReadableLater(uint32_t aForm)
{
    auto* form = TESForm::GetById(aForm);
    auto* object = form && form->formType == FormType::Reference ? static_cast<TESObjectREFR*>(form) : nullptr;
    if (!object || object->IsDeleted() || object->IsDisabled())
        return false;
    auto* node = object->GetNiNode();
    if (!node)
        return true;
    const auto parts = CollisionObjectsOf(*node);
    return !parts.empty() && std::ranges::all_of(parts, [](const auto* apPart) {
        const auto* body = apPart && apPart->body ? apPart->body->referencedObject : nullptr;
        return body && !WorldOf(*body) && body->IsDynamic();
    });
}
} // namespace

bool Simulation::Observe(Model& aModel, BodyRead& aRead, TESObjectREFR& aObject, BodyId aId, BodyPhase aPhase)
{
    if (aObject.IsDeleted() || aObject.IsDisabled() || !aObject.parentCell)
        return false;
    auto* node = aObject.GetNiNode();
    if (!node)
        return false;
    aModel.form = aObject.formID;
    aModel.identity = &aObject;
    aModel.node = node;
    aRead.model = reinterpret_cast<uintptr_t>(node);
    auto& sample = aRead.sample;
    sample.id = aId;
    sample.phase = aPhase;
    const auto& p = aObject.position;
    sample.root = {PlaceKey(aObject), p.x, p.y, p.z, aObject.rotation.z, aObject.rotation.x};
    if (aPhase == BodyPhase::Standing)
        return true;
    if (aPhase == BodyPhase::Loose)
    {
        aModel.collisions = CollisionObjectsOf(*node);
        // A chain may have a permanently fixed peg. Keep the order of all simulated links.
        std::erase_if(aModel.collisions, [](const auto* apCollision) {
            const auto* rigid = apCollision && apCollision->body ? apCollision->body->referencedObject : nullptr;
            return rigid && rigid->motionType == hkpRigidBody::kFixed;
        });
        for (const auto* collision : aModel.collisions)
            aModel.parts.push_back(collision ? collision->body : nullptr);
    }
    else
    {
        sample.root.lying = true;
        aModel.parts = RagdollBodiesOf(aObject);
        aModel.held = HeldBodiesOf(aObject);
    }
    if (aModel.parts.empty() || aModel.parts.size() > 255)
        return false;
    for (auto* part : aModel.parts)
        if (!ReadPart(part, aRead))
            return false;
    aRead.model = reinterpret_cast<uintptr_t>(aModel.parts.front()->referencedObject);
    for (size_t i = 0; i < aModel.collisions.size(); ++i)
        if (Behind(aModel.collisions[i]->sceneObject, sample.parts[i]))
            aModel.behind.push_back(aModel.collisions[i]);
    aRead.nodeBehind = !aModel.behind.empty();
    return true;
}

std::optional<BodyRead> Simulation::Inspect(SubjectId aObject) const
{
    auto* object = m_canAct() ? Loose(aObject) : nullptr;
    BodyRead read;
    Model model;
    if (object && Observe(model, read, *object, {aObject}, BodyPhase::Loose))
        return read;
    return {};
}

uint64_t Simulation::ModelOf(SubjectId aId) const
{
    auto* object = m_canAct() ? Loose(aId) : nullptr;
    return object && !object->IsDeleted() ? reinterpret_cast<uintptr_t>(object->GetNiNode()) : 0;
}

bool Simulation::SetMotion(const BodySetting& aSetting)
{
    auto* object = m_canAct() ? Loose(aSetting.object) : nullptr;
    auto* node = object && !object->IsDeleted() ? object->GetNiNode() : nullptr;
    return node && node->SetMotionType(aSetting.motion, true, false, aSetting.activate);
}

namespace
{
// A loaded loose item whose first body is keyframed: it follows its node (bhkNiCollisionObject::UpdateWorldData 78378).
TESObjectREFR* KeyframedItem(SubjectId aObject)
{
    auto* object = Loose(aObject);
    auto* node = object && !object->IsDeleted() ? object->GetNiNode() : nullptr;
    auto* cell = object ? object->GetParentCellEx() : nullptr;
    if (!node || !cell)
        return nullptr;
    const auto collisions = CollisionObjectsOf(*node);
    const auto* rigid = !collisions.empty() && collisions.front() && collisions.front()->body
                            ? collisions.front()->body->referencedObject
                            : nullptr;
    return rigid && rigid->motionType == hkpRigidBody::kKeyframed ? object : nullptr;
}

// Each collision part's node (the one its body moves), in collision order; empty if one has none.
std::vector<NiAVObject*> PartNodes(TESObjectREFR& aObject)
{
    std::vector<NiAVObject*> nodes;
    auto* root = aObject.GetNiNode();
    for (const auto* collision : root ? CollisionObjectsOf(*root) : std::vector<bhkNiCollisionObject*>{})
    {
        if (!collision || !collision->sceneObject)
            return {};
        nodes.push_back(collision->sceneObject);
    }
    return nodes;
}
} // namespace

std::optional<KeyframedPose> Simulation::KeyframedPlace(SubjectId aObject) const
{
    auto* object = m_canAct() ? KeyframedItem(aObject) : nullptr;
    if (!object)
        return {};
    KeyframedPose pose{
        ObjectPose{object->GetParentCellEx()->formID, object->position.Values(), object->rotation.Values()}, {}};
    for (const auto* node : PartNodes(*object))
    {
        const auto& local = node->local;
        const auto q = glm::normalize(Rotation(local));
        const auto& at = local.translate;
        pose.parts.push_back({{at.x, at.y, at.z}, {q.x, q.y, q.z, q.w}});
    }
    return pose;
}

bool Simulation::PlaceKeyframed(SubjectId aObject, const KeyframedPose& aPose)
{
    // Within its own cell only: MoveTo disables and enables the reference.
    const auto& aPlace = aPose.place;
    auto* object = m_canAct() ? KeyframedItem(aObject) : nullptr;
    if (!object || object->GetParentCellEx()->formID != aPlace.cell)
        return false;
    Shift(*object, aPlace.position, aPlace.rotation);
    // A part that fell before the keyframe keeps the node it wrote (SetMotionType 77866 leaves nodes alone): put each
    // at the host's, then reset the bodies to their nodes (BSFadeNode::UpdateCollisionObject 78383).
    const auto parts = PartNodes(*object);
    const bool posed = !aPose.parts.empty() && parts.size() == aPose.parts.size();
    for (std::size_t i = 0; posed && i < parts.size(); ++i)
    {
        const auto& part = aPose.parts[i];
        auto& local = parts[i]->local;
        local.translate = NiPoint3(part.position.x, part.position.y, part.position.z);
        const auto rotation = glm::mat3_cast(glm::quat(part.rotation.w, part.rotation.x, part.rotation.y, part.rotation.z));
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                local.rotate[row][col] = rotation[col][row];
    }
    if (auto* node = object->GetNiNode())
    {
        node->Update(NiUpdateData::kDirty);
        if (posed)
        {
            ENGINE_FUNCTION(collision, 78383);
            collision(node, true);
        }
    }
    return true;
}

void Simulation::ReadStranded(BodyScene& aScene)
{
    // FollowNode takes the lock under Skyrim's own, so ask the engine nothing while holding it.
    std::map<uint32_t, Stranded::Item> done;
    {
        std::lock_guard guard(m_stranded.lock);
        done = m_stranded.items;
    }
    std::erase_if(done, [&](const auto& aRow) {
        const auto& [form, item] = aRow;
        auto* found = TESForm::GetById(form);
        auto* object = found && found->formType == FormType::Reference ? static_cast<TESObjectREFR*>(found) : nullptr;
        const auto id = !object ? std::nullopt : IsCreated(form) ? PlacedId(object) : std::optional{SubjectId{form}};
        if (!id || KeyframedItem(*id) != object)
            return false;
        const auto* cell = object->GetParentCellEx();
        auto* world = cell->worldspace;
        const auto* ground = !world ? cell : item.grid ? world->FindCellAt(item.grid->x, item.grid->y) : nullptr;
        const auto& hangs = object->GetNiNode()->world.translate;
        aScene.stranded.emplace(
            *id, StrandedItem{item.motion,
                              {cell->formID, hangs.Values(), object->rotation.Values()},
                              {cell->formID, object->position.Values(), object->GetStartingAngle().Values()},
                              ground && ground->IsFullyLoaded()});
        return true;
    });
    if (done.empty())
        return;
    std::lock_guard guard(m_stranded.lock);
    std::erase_if(m_stranded.items, [&](const auto& aRow) {
        const auto row = done.find(aRow.first);
        return row != done.end() && row->second == aRow.second;
    });
}

// One read: whom to look at, and what Skyrim reported since the last one.
struct Simulation::Pass
{
    BodyScene& scene;
    std::span<const BodyId> sleeping;
    std::set<BodyId> watch;
    uint32_t handle{}; // in this player's grip
    uint32_t held{};   // its form
    Batch events;
    std::set<uint32_t> unread;

    void Watch(uint32_t aForm)
    {
        if (!IsCreated(aForm))
            watch.insert({SubjectId{aForm}});
        else if (auto* form = TESForm::GetById(aForm); form && form->formType == FormType::Reference)
            if (const auto alias = PlacedId(static_cast<TESObjectREFR*>(form)))
                watch.insert({*alias});
    }
};

void Simulation::WatchReported(Pass& aPass)
{
    // Change takes the lock under Skyrim's own, so ask the engine nothing while holding it.
    {
        std::lock_guard guard(m_unread.lock);
        aPass.unread.swap(m_unread.forms);
    }
    if (aPass.held)
        aPass.Watch(aPass.held);
    for (const auto& [form, event] : aPass.events.changed)
    {
        aPass.Watch(form);
        if (event.followed)
            aPass.unread.insert(form);
    }
    for (const auto form : aPass.unread)
        aPass.Watch(form);
    for (const auto& [body, form] : aPass.events.pushes)
        aPass.Watch(form);
}

void Simulation::ReadActor(Pass& aPass, Actor* apActor, ActorLife aLife, bool aCopy)
{
    if (!apActor)
        return;
    const BodyId id{aLife.actor, aLife.life};
    if (aCopy)
    {
        m_next->copies.insert(apActor);
        if (const auto* controller = Controller(apActor))
            m_next->controllers.insert(controller);
        m_present.emplace(id, Copy{apActor->formID, apActor});
    }
    // Keep the life that started this grip. Its copy may already have been
    // rebound or removed before the next between-frames pass.
    if (!m_grabHandle && aPass.handle && aPass.held == apActor->formID)
    {
        m_grabHandle = aPass.handle;
        m_grabbedActor = id;
    }
    const auto state = apActor->actorState.GetKnockState();
    const bool dead = apActor->IsDead();
    if ((!dead && !state && !aPass.watch.contains(id)) || apActor->IsInKillMove() || !apActor->currentProcess)
        return;
    if (dead && apActor->formID != aPass.held && std::ranges::binary_search(aPass.sleeping, id) &&
        !RagdollAwake(*apActor))
        return;
    const auto phase = dead         ? BodyPhase::Dead
                       : !state     ? BodyPhase::Standing
                       : state <= 4 ? BodyPhase::Down
                                    : BodyPhase::Rising;
    BodyRead read;
    Model model;
    if (!Observe(model, read, *apActor, id, phase))
        return;
    read.held = id == m_grabbedActor;
    aPass.scene.reads.emplace(id, std::move(read));
    m_scene.emplace(id, std::move(model));
}

void Simulation::ReadLoose(Pass& aPass, BodyId aId)
{
    auto* object = Loose(aId.subject);
    Model model;
    BodyRead read;
    if (!object || !Observe(model, read, *object, aId, BodyPhase::Loose))
        return;
    read.held = aPass.held == model.form;
    if (read.held)
        for (const auto* part : model.parts)
            m_next->hand.insert(part->referencedObject);
    const auto& changed = aPass.events.changed;
    if (const auto event = changed.find(model.form); event != changed.end())
    {
        read.changed = true;
        read.placed = event->second.placed;
        read.followed = event->second.followed;
        read.followApart = event->second.followApart;
        read.axis = event->second.axis;
    }
    if (aPass.unread.erase(model.form) && !read.changed)
        read.changed = read.placed = read.followed = true;
    read.touched = std::ranges::any_of(model.parts, [&](const auto* apPart) {
        const auto found = aPass.events.pushes.find(apPart->referencedObject);
        return found != aPass.events.pushes.end() && found->second == model.form;
    });
    aPass.scene.reads.emplace(aId, std::move(read));
    m_scene.emplace(aId, std::move(model));
}

// Collision entries are hints only. Match an address against this frame's live
// parts and never follow a pointer returned from a released Havok lock.
void Simulation::FindContacts(BodyScene& aScene) const
{
    std::map<const hkpRigidBody*, BodyId> owners;
    for (const auto& [id, model] : m_scene)
        for (const auto* part : model.parts)
            owners.emplace(part->referencedObject, id);
    for (const auto& [id, model] : m_scene)
        if (id.life == LifeId{} && aScene.reads.at(id).awake)
            for (const auto* part : model.parts)
                for (const auto* partner : TouchingOf(*part))
                    if (const auto it = owners.find(partner); it != owners.end() && it->second != id)
                        aScene.reads.at(id).contacts.push_back(it->second);
}

BodyScene Simulation::Read(const CopyView& aView, std::span<const ActorSource> aSources,
                            std::span<const BodyId> aWatch, std::span<const BodyId> aSleeping)
{
    BodyScene scene;
    m_scene.clear();
    m_present.clear();
    if (!m_canAct())
        return scene;
    if (!m_jobs.Read())
        m_jobs.Reset();
    m_next = std::make_shared<Jobs>();
    const auto jobs = m_jobs.Read();
    if (!jobs)
        return scene;
    scene.observed = true;
    m_next->events = jobs->events ? jobs->events : std::make_shared<Events>();
    const auto* player = PlayerCharacter::Get();
    m_next->local = Controller(player);
    Pass pass{scene, aSleeping, {aWatch.begin(), aWatch.end()}};
    pass.handle = player && player->grabMode == 1 ? player->grabbedObject : 0;
    pass.held = pass.handle ? TESObjectREFR::FormIdByHandle(pass.handle) : 0;
    if (pass.handle != m_grabHandle)
    {
        m_grabHandle = 0;
        m_grabbedActor = {};
    }
    pass.events = m_next->events->Take();
    scene.settings = std::move(pass.events.settings);
    ReadStranded(scene);
    WatchReported(pass);

    for (const auto& source : aSources)
    {
        const Reference ref(source);
        ReadActor(pass, ref.Get(), source.body, false);
    }
    for (const auto& [id, row] : aView.actors)
        if (row.binding && row.ready && row.record.owner != aView.here)
        {
            const auto ref = m_copies.Resolve(*row.binding);
            ReadActor(pass, ref.Get(), row.record.actor.body, true);
        }
    if (m_grabHandle)
        scene.grabbedActor = m_grabbedActor;
    for (const auto id : pass.watch)
        if (id.life == LifeId{})
            ReadLoose(pass, id);

    std::erase_if(pass.unread, [](uint32_t aForm) { return !ReadableLater(aForm); });
    if (!pass.unread.empty())
    {
        std::lock_guard guard(m_unread.lock);
        m_unread.forms.merge(pass.unread);
    }
    FindContacts(scene);
    return scene;
}
} // namespace Coop::Native
