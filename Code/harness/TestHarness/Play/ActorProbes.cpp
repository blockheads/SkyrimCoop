#include <AI/AITimer.h>
#include <Camera/PlayerCamera.h>
#include <Combat/CombatBehavior.h>
#include <Combat/CombatController.h>
#include <Combat/CombatGroup.h>
#include <Combat/CombatInventory.h>
#include <Forms/ActorValueInfo.h>
#include <Functions/Actor.h>
#include <Functions/Graphics.h>
#include <Havok/Raycast.h>
#include <Interface/CrosshairPickData.h>
#include <Interface/Menus/HUDMenuUtils.h>
#include <NetImmerse/NiCamera.h>
#include <NetImmerse/NiNode.h>
#include <RTTI.h>
#include <TES.h>
#include <TestHarness/Play/ActorProbes.h>
#include <adapters/Actors/Reference.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <format>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;
using Point = std::array<float, 3>;

Point Coordinates(const glm::vec3& aPoint)
{
    return {aPoint.x, aPoint.y, aPoint.z};
}

Json Ray(const glm::vec3& aFrom, const glm::vec3& aTo, uint32_t aThrough = 0)
{
    const auto hit = GameRaycast::CastRay(Coordinates(aFrom).data(), Coordinates(aTo).data(), 30, aThrough);
    if (!hit)
        return nullptr;
    if (!hit->Hit)
        return {{"hit", false}, {"distance", hit->Distance}};
    return {{"hit", true},           {"point", hit->Point}, {"normal", hit->Normal}, {"distance", hit->Distance},
            {"ref", hit->Reference}, {"layer", hit->Layer}};
}

Json Candidates(Actor& aActor, CombatGroup& aGroup)
{
    struct Target
    {
        uint32_t handle;
        int32_t detection;
        uint16_t attackers;
        uint16_t flags;
        float stealth;
    };
    std::vector<Target> targets;
    {
        const BSReadLockGuard guard(aGroup.lock);
        for (const auto& entry : aGroup.targets)
            targets.push_back({entry.targetHandle, entry.detectLevel, entry.attackerCount,
                               static_cast<uint16_t>(entry.flags), entry.stealthPoints});
    }

    auto rows = Json::array();
    for (const auto& entry : targets)
    {
        const Coop::Native::Reference ref(entry.handle);
        auto* target = ref.Get();
        if (!target)
            continue;
        ENGINE_FUNCTION(light, 37775);
        ENGINE_FUNCTION(rawLight, 39509);
        bool unused{};
        rows.push_back({{"actor", target->formID},
                        {"detection", entry.detection},
                        {"attackers", entry.attackers},
                        {"flags", entry.flags},
                        {"stealth", entry.stealth},
                        {"line_of_sight", aActor.HasLineOfSight(target, unused)},
                        {"clear_path", GameRaycast::HasClearPath(&aActor, target)},
                        {"invisible", target->GetActorValue(ActorValueInfo::kInvisibility) > 0},
                        {"sneaking", target->actorState.IsSneaking()},
                        {"light", light(target)},
                        {"raw_light", target->currentProcess ? rawLight(target->currentProcess) : -1.f}});
    }
    return rows;
}

void TargetMotion(Json& aReply, Actor& aActor, Actor& aTarget)
{
    ENGINE_FUNCTION(predicted, 47309);
    ENGINE_FUNCTION(margin, 50643);
    ENGINE_FUNCTION(reach, 47336);
    Point next{};
    predicted(&aTarget, 0.5f, next.data());
    float range{}, maximum{};
    margin(&aActor, &aTarget, &range, &maximum);
    aReply["target_position"] = Coordinates(glm::vec3(aTarget.position));
    aReply["target_predicted"] = next;
    aReply["margin"] = range;
    aReply["margin_max"] = maximum;
    aReply["target_reach"] = reach(&aTarget, &aActor);
    auto* mover = reinterpret_cast<MovementController*>(aTarget.movementDrivenControl);
    if (!mover)
        return;
    POINTER_SKYRIMSE(void, pathFollowing, 412229);
    if (const auto* following =
            static_cast<const MovementQueryPathFollowing*>(mover->pVtable->QueryInterface(mover, pathFollowing.Get())))
    {
        aReply["target_path_state"] = following->state;
        aReply["target_path_points"] = following->pPath ? following->pPath->pointCount : 0;
    }
}

Json Behavior(const CombatBehaviorController& aBehavior)
{
    auto paths = Json::array();
    const auto append = [&paths](const CombatBehaviorThread* apThread) {
        if (!apThread)
            return;
        const bool local = (apThread->frameCapacity >> 31) != 0;
        const auto* frames = local ? apThread->localFrames : apThread->pHeapFrames;
        if (!frames || apThread->frameCount > (local ? std::size(apThread->localFrames) : apThread->frameCapacity))
            return;
        std::string path;
        for (uint32_t i = 0; i < apThread->frameCount; ++i)
            if (const auto* node = frames[i].pNode)
            {
                if (!path.empty())
                    path += " > ";
                path += node->name.data ? node->name.data : "?";
            }
        paths.push_back(std::move(path));
    };
    append(aBehavior.pDefaultThread);
    for (const auto* thread : aBehavior.activeThreads)
        if (thread != aBehavior.pDefaultThread)
            append(thread);
    return paths;
}

Json SightRays(Actor& aDetector, Actor& aTarget)
{
    ENGINE_FUNCTION(losLocation, 37771);
    ENGINE_FUNCTION(losToPoint, 37770);
    ENGINE_FUNCTION(findRef, 19750);
    Point eye{};
    losLocation(&aDetector, eye.data(), 1);
    auto rays = Json::array();
    for (const uint32_t location : {3u, 2u, 4u})
    {
        Point to{}, at{};
        losLocation(&aTarget, to.data(), location);
        auto* node = losToPoint(&aDetector, to.data(), at.data(), 7.f);
        const auto* ref = node ? findRef(node) : nullptr;
        const auto hit = ref ? ref->formID : 0;
        const std::string name = node && node->name ? node->name : "";
        const auto cast = GameRaycast::CastRay(eye.data(), to.data(), 41, aDetector.formID, aDetector.parentCell);
        rays.push_back({{"location", location},
                        {"to", to},
                        {"hit", node != nullptr},
                        {"hit_at", at},
                        {"hit_ref", std::format("{:X}", hit)},
                        {"hit_node", name},
                        {"cast_layer", cast && cast->Hit ? cast->Layer : 0},
                        {"cast_ref", std::format("{:X}", cast && cast->Hit ? cast->Reference : 0)},
                        {"sees", !node || hit == aTarget.formID}});
    }
    return rays;
}
} // namespace

Json CombatTargets(Actor& aActor)
{
    ENGINE_FUNCTION(isFleeing, 37577);
    const auto* target = aActor.GetCombatTarget();
    Json reply{{"ok", true},
               {"combat_state", aActor.GetCombatState()},
               {"actor_target", TESObjectREFR::FormIdByHandle(aActor.combatHandle)},
               {"papyrus_target", target ? target->formID : 0},
               {"is_fleeing", isFleeing(&aActor)},
               {"controller_target", 0},
               {"candidates", Json::array()}};
    const auto* controller = aActor.pCombatController;
    auto* group = controller ? controller->pCombatGroup : nullptr;
    if (auto* player = PlayerCharacter::Get(); &aActor == player)
        group = player->combatGroup;
    if (group)
        reply["candidates"] = Candidates(aActor, *group);
    if (!controller)
        return reply;
    reply["inactive"] = controller->inactive;
    reply["ignoring"] = controller->ignoringCombat;
    reply["stopped"] = controller->stoppedCombat;
    reply["low_movement_delta"] = controller->unk4C;
    reply["areas"] = controller->areas.length;
    if (const auto* state = controller->pState)
    {
        reply["since_attacked"] = AITimer::GetAITime() - state->lastAttackedTime;
        reply["fleeing"] = state->isFleeing;
        reply["detected"] = state->isDetected;
        reply["target_lost"] = state->targetLost;
        reply["unreachable"] = state->unreachableLocations.length;
    }
    if (const auto* inventory = controller->pInventory)
    {
        reply["close_range"] = inventory->closeRange;
        reply["reach"] = inventory->reach;
    }
    if (controller->pBehaviorController)
        reply["behavior"] = Behavior(*controller->pBehaviorController);
    const Coop::Native::Reference ref(controller->targetHandle);
    if (auto* current = ref.Get())
    {
        reply["controller_target"] = current->formID;
        TargetMotion(reply, aActor, *current);
    }
    return reply;
}

Json Sight(Actor& aActor, uint32_t aTarget)
{
    auto* target = Cast<Actor>(TESForm::GetById(aTarget));
    if (!target || target->IsDeleted() || !aActor.currentProcess || !target->currentProcess)
        return {{"ok", false}, {"error", "sight requires two actors with processes"}};
    const Coop::Native::Reference pin(target->GetHandle().handle.iBits, target, aTarget);
    if (!pin.Get())
        return {{"ok", false}, {"error", "sight target no longer available"}};
    ENGINE_FUNCTION(calculateLos, 37768);
    ENGINE_FUNCTION(angle, 37773);
    ENGINE_FUNCTION(detection, 37774);
    POINTER_SKYRIMSE(Setting, viewCone, 370394);
    const auto halfCone = std::bit_cast<float>(static_cast<uint32_t>(viewCone.Get()->data)) * 0.5f;
    const glm::vec3 position(target->position);
    const auto los = calculateLos(&aActor, target, -1.f);
    uint32_t location{};
    int32_t level{};
    bool inView{}, lineOfSight{};
    Point seenAt{};
    float sound{}, sight{}, sneak{};
    detection(&aActor, target, &level, &inView, &lineOfSight, &location, seenAt.data(), &sound, &sight, &sneak);
    return {{"ok", true},
            {"combat_target", std::format("{:X}", TESObjectREFR::FormIdByHandle(aActor.combatHandle))},
            {"angle", glm::degrees(angle(&aActor, Coordinates(position).data()))},
            {"half_cone", halfCone},
            {"distance", glm::distance(position, glm::vec3(aActor.position))},
            {"los", los},
            {"level", level},
            {"in_view", inView},
            {"line_of_sight", lineOfSight},
            {"sound", sound},
            {"sight", sight},
            {"sneak", sneak},
            {"target_noise", target->iActionValue},
            {"target_noise_timer", target->fTimerOnAction},
            {"rays", SightRays(aActor, *target)}};
}

Json CameraProbe(const Json& aRequest)
{
    const auto* camera = PlayerCamera::Get();
    const auto* root = NiCamera::WorldRoot();
    if (!camera || !root)
        return {{"ok", false}, {"error", "no camera"}};
    const auto& rotation = root->world.rotate;
    const glm::vec3 position(root->world.translate);
    const auto forward = glm::normalize(glm::vec3(rotation[0][0], rotation[1][0], rotation[2][0]));
    const auto* pick = CrosshairPickData::Get();
    Json reply{{"ok", true},
               {"state", camera->state ? camera->state->id : 0},
               {"position", Coordinates(position)},
               {"forward", Coordinates(forward)},
               {"yaw", glm::degrees(std::atan2(forward.x, forward.y))},
               {"pitch", glm::degrees(std::asin(std::clamp(-forward.z, -1.f, 1.f)))},
               {"crosshair", pick ? TESObjectREFR::FormIdByHandle(pick->targetHandle) : 0},
               {"following", 0},
               {"looking", Ray(position, position + forward * 4096.f)}};
    const Coop::Native::Reference ref(camera->cameraTarget);
    if (auto* actor = ref.Get())
    {
        reply["following"] = actor->formID;
        static const BSFixedString s_head("NPC Head [Head]");
        auto* skeleton = actor->GetNiNode();
        const auto* node = skeleton ? skeleton->GetByName(s_head) : nullptr;
        const auto head = node ? glm::vec3(node->world.translate) : glm::vec3(actor->position) + glm::vec3(0, 0, 115);
        reply["followed_head"] = Coordinates(head);
        reply["sight"] = glm::distance(head, position) > 20.f ? Ray(head, position, actor->formID) : Json();
    }
    if (const auto form = aRequest.value("target", 0u))
    {
        auto* target = Cast<Actor>(TESForm::GetById(form));
        if (!target || target->IsDeleted())
            return {{"ok", false}, {"error", "no camera target actor"}};
        const auto head = glm::vec3(target->position) + glm::vec3(0, 0, 115);
        NiPoint3 screen{};
        const bool visible = HUDMenuUtils::WorldPtToScreenPt3(NiPoint3(head), screen) && screen.z > 0.f;
        const auto cosine = glm::dot(forward, glm::normalize(head - position));
        reply["target"] = {{"on_screen", visible},
                           {"screen", {screen.x, screen.y}},
                           {"off_center", glm::degrees(std::acos(std::clamp(cosine, -1.f, 1.f)))}};
    }
    return reply;
}
} // namespace TestHarness
