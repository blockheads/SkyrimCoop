#include <Actor.h>
#include <Animation/GraphReference.h>
#include <BSAnimationGraphManager.h>
#include <Functions/Core.h>
#include <Functions/Graphics.h>
#include <Functions/Havok.h>
#include <Havok/Ragdoll.h>
#include <Havok/bhkCharacterController.h>
#include <Interface/CrosshairPickData.h>
#include <Misc/BSFixedString.h>
#include <NetImmerse/NiNode.h>
#include <RTTI.h>
#include <TestHarness/Play/BodyParts.h>
#include <Utils.h>
#include <format>
#include <utility>
#include <vector>

namespace TestHarness::Bodies
{
Point Coordinates(const NiPoint3& aPoint)
{
    return {aPoint.x, aPoint.y, aPoint.z};
}

namespace
{
Point Vector(const float* aValues, float aScale = cHavokToGame)
{
    return {aValues[0] * aScale, aValues[1] * aScale, aValues[2] * aScale};
}

const NiAVObject* Node(const hkpRigidBody& aBody)
{
    ENGINE_FUNCTION(find, 15870);
    return find(&aBody.collidable);
}

void ReadRigid(const hkpRigidBody& aBody, Part& aPart)
{
    aPart.motion = aBody.motionType;
    aPart.filter = aBody.CollisionFilterInfo();
    aPart.position = Vector(aBody.translation);
    aPart.velocity = Vector(aBody.linearVelocity);
    aPart.spin = Vector(aBody.angularVelocity, 1.f);
    const auto& r = aBody.rotations[1];
    const glm::quat rotation{r[3], r[0], r[1], r[2]};
    const auto q = glm::dot(rotation, rotation) > 0 ? glm::normalize(rotation) : rotation;
    aPart.rotation = {q.x, q.y, q.z, q.w};
    if (!aBody.world)
        return;
    aPart.inWorld = true;
    aPart.awake = aBody.IsActive();
    aPart.island = aBody.simulationIsland ? aBody.simulationIsland->entityCount : 0;
    for (size_t i = 0; i < 2; ++i)
    {
        aPart.counts[i] = aBody.deactivationInactiveFrames[i] & 0x7F;
        aPart.fastest[i] = aBody.deactivationReference[i][3];
    }
}

Json Capsule(const Actor& aActor, const bhkCharacterController& aController)
{
    uint32_t filter{};
    aController.GetCollisionFilterInfo(filter);
    alignas(16) float position[4]{}, velocity[4]{};
    aController.GetPositionImpl(position, false);
    aController.GetLinearVelocityImpl(velocity);
    return {{"flags", aController.flags}, {"filter", filter}, {"state", aController.state}, {"size", aController.size},
            {"position", Vector(position)}, {"velocity", Vector(velocity)}, {"step_velocity", Vector(aController.outVelocity)},
            {"tilt", {aController.pitchAngle, aController.rollAngle}}, {"actor_position", Coordinates(aActor.position)}};
}

Json Skeleton(const BShkbAnimationGraph& aGraph, NiAVObject& aDrawn)
{
    Json result{{"root_is_drawn", aGraph.rootNode == &aDrawn}, {"bone_nodes", aGraph.boneNodes.length}};
    if (const auto* origin = aGraph.character.worldFromModel)
        result["world_from_model"] = Vector(origin, 1.f);
    auto nodes = Json::array();
    for (const auto* name : {"NPC Root [Root]", "NPC COM [COM ]", "NPC Pelvis [Pelv]", "NPC L Foot [Lft ]"})
    {
        const auto* node = aDrawn.GetByName(BSFixedString(name));
        Json row{{"name", name}, {"drawn", node != nullptr}, {"written", false}};
        if (node)
        {
            for (uint32_t i = 0; i < aGraph.boneNodes.length; ++i)
                if (aGraph.boneNodes.data[i].node == node)
                {
                    row["written"] = true;
                    break;
                }
            row["local"] = Coordinates(node->local.translate);
            row["world"] = Coordinates(node->world.translate);
            POINTER_SKYRIMSE(void, blendTable, 239339);
            const auto* collision = node->collisionObject;
            if (collision && *reinterpret_cast<void* const*>(collision) == blendTable.Get())
            {
                const auto* blend = static_cast<const bhkBlendCollisionObject*>(collision);
                row["blend"] = blend->blendStrength;
                row["blend_motion"] = blend->motionType;
            }
        }
        nodes.push_back(std::move(row));
    }
    result["nodes"] = std::move(nodes);
    return result;
}

Json Driver(const BShkbAnimationGraph& aGraph)
{
    const auto* driver = aGraph.character.ragdollDriver;
    if (!driver || !driver->ragdoll)
        return nullptr;
    ENGINE_FUNCTION(listed, 63564);
    Json result{{"enabled", driver->isEnabled}, {"powered", driver->isPoweredControllerEnabled},
                {"rigid_body", driver->isRigidBodyControllerEnabled}, {"pose_was_used", driver->ragdollPoseWasUsed},
                {"all_keyframed", driver->allBonesKeyframed}, {"steps_physics", aGraph.hkWorldM != nullptr},
                {"listed", listed(&aGraph)}};
    const auto* output = aGraph.generatorOutputs[0];
    if (const auto* tracks = output ? output->tracks : nullptr)
    {
        constexpr std::pair<int, const char*> names[] = {
            {4, "rigid_body"}, {6, "powered"}, {8, "keyframed_bones"}, {9, "keyframe_targets"}};
        for (const auto& [index, name] : names)
            if (index < tracks->numTracks)
                result["tracks"][name] = tracks->headers[index].onFraction;
    }
    return result;
}

Json Graph(Actor& aActor, bool aSkeleton)
{
    auto* drawn = aSkeleton ? aActor.Get3D1(false) : nullptr;
    Json result;
    WithGraphReference<BSAnimationGraphManager>(
        [&](auto** out) { return EngineVirtual(aActor.animationGraphHolder).GetBSAnimationGraph(out); },
        [&](auto* manager) {
            const BSScopedLock<BSRecursiveLock> lock(manager->lock);
            if (const auto* graph = manager->GetGraph())
            {
                if (!aSkeleton)
                    result = Driver(*graph);
                else if (drawn)
                    result = Skeleton(*graph, *drawn);
            }
            return !result.is_null();
        });
    return result;
}

using Parts = std::vector<bhkWorldObject*>;

int Index(const Parts& aParts, const hkpRigidBody* apBody)
{
    for (size_t i = 0; i < aParts.size(); ++i)
        if (aParts[i] && aParts[i]->referencedObject == apBody)
            return static_cast<int>(i);
    return -1;
}

Json Contacts(const Parts& aParts)
{
    auto contacts = Json::array();
    for (size_t i = 0; i < aParts.size(); ++i)
    {
        if (!aParts[i])
            continue;
        for (const auto& partner : CollisionPartnersOf(*aParts[i]))
        {
            Json row{{"body", i}, {"layer", partner.Filter & 0x7F}, {"group", partner.Filter >> 16},
                     {"motion", -1}, {"ref", 0}, {"ragdoll_index", -1}};
            if (const auto* body = partner.pOwner)
            {
                row["motion"] = body->motionType;
                row["ragdoll_index"] = Index(aParts, body);
                if (const auto* ref = ReferenceOf(*body))
                    row["ref"] = ref->formID;
                if (const auto* node = Node(*body))
                    row["node"] = std::format("{}/{}", node->parent && node->parent->name ? node->parent->name : "",
                                             node->name ? node->name : "");
            }
            contacts.push_back(std::move(row));
        }
    }
    return {{"ok", true}, {"contacts", std::move(contacts)}};
}

float Mass(const Parts& aParts)
{
    float total = 0;
    for (const auto* part : aParts)
        if (part)
            total += BodyMass(*part);
    return total;
}
} // namespace

Part ReadPart(const bhkWorldObject* apPart, bool aBone)
{
    Part result;
    const auto* body = apPart ? apPart->referencedObject : nullptr;
    if (!body)
        return result;
    if (auto* world = WorldOf(*body))
    {
        const BSReadLockGuard lock(world->worldLock);
        ReadRigid(*body, result);
    }
    else if (!body->world)
        ReadRigid(*body, result); // A detached ragdoll can still pose its bones.
    if (aBone)
        if (const auto* node = Node(*body))
            result.bone = Coordinates(node->world.translate);
    return result;
}

Json Part::Write(bool aSleep) const
{
    if (motion < 0)
        return nullptr;
    Json row{{"in_world", inWorld}, {"motion", motion}, {"awake", awake}, {"group", filter >> 16}, {"layer", filter & 0x7F},
             {"position", position}, {"rotation", rotation}, {"velocity", velocity}, {"spin", spin}};
    if (bone)
        row["bone"] = *bone;
    if (aSleep && inWorld)
        row["sleep"] = {{"counts", counts}, {"fastest", fastest}, {"island", island}};
    return row;
}

Json Inspect(std::string_view aCommand, Actor& aActor)
{
    const auto* controller = Controller(aActor);
    if (aCommand == "controller")
    {
        if (!controller)
            return Error("no actor controller");
        auto result = Capsule(aActor, *controller);
        result["ok"] = true;
        return result;
    }
    if (aCommand == "skeleton")
    {
        auto result = Graph(aActor, true);
        if (result.is_null())
            return Error("no drawn 3D or active graph");
        result["ok"] = true;
        return result;
    }
    const auto parts = RagdollBodiesOf(aActor);
    if (aCommand == "ragdoll_contacts")
        return Contacts(parts);

    Json result{{"ok", true}, {"bodies", Json::array()}};
    for (const auto* part : parts)
    {
        auto value = ReadPart(part, true).Write(false);
        if (value.is_null())
            return Error("incomplete ragdoll");
        if (!value.contains("bone"))
            value["bone"] = nullptr;
        result["bodies"].push_back(std::move(value));
    }
    if (controller)
        result["controller"] = Capsule(aActor, *controller);
    if (auto driver = Graph(aActor, false); !driver.is_null())
        result["driver"] = std::move(driver);
    if (const auto* root = aActor.GetNiNode())
    {
        ENGINE_FUNCTION(totalMass, 26020);
        result["mass"] = {{"total", totalMass(root)}, {"ragdoll", Mass(parts)}, {"held", Mass(HeldBodiesOf(aActor))}};
    }
    const auto* pick = CrosshairPickData::Get();
    if (const auto* picked = pick ? pick->targetCollider : nullptr; picked && picked->referencedObject)
    {
        const auto* body = picked->referencedObject;
        const auto filter = body->CollisionFilterInfo();
        result["picked"] = {{"ragdoll_index", Index(parts, body)}, {"layer", filter & 0x7F},
                            {"group", filter >> 16}, {"motion", body->motionType}};
    }
    return result;
}
} // namespace TestHarness::Bodies

nlohmann::json TestHarness::BodyCollisions(TESObjectREFR& aRef)
{
    auto rows = nlohmann::json::array();
    if (auto* node = aRef.IsDeleted() ? nullptr : aRef.GetNiNode())
        for (const auto* collision : CollisionObjectsOf(*node))
        {
            auto row = Bodies::ReadPart(collision->body, false).Write(false);
            if (row.is_null())
                continue;
            const auto* object = collision->sceneObject;
            row["node"] = object && object->name ? object->name : "";
            row["flags"] = collision->flags;
            row["offset"] = Cast<bhkRigidBodyT>(collision->body) != nullptr;
            rows.push_back(std::move(row));
        }
    return rows;
}
