#include <Camera/PlayerCamera.h>
#include <Functions/References.h>
#include <Havok/Raycast.h>
#include <Play/Runtime.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/ActionSteer.h>
#include <TestHarness/Play/ControlStage.h>
#include <format>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace TestHarness::Controls
{
namespace
{
using Vec = glm::vec3;
using GameRaycast::RayHit;

void Turn(PlayerCharacter& aPlayer, const Vec& aEye, const Vec& aTarget)
{
    const Vec delta = aTarget - aEye;
    const auto aim = ActionSteer::AimRadians(delta.x, delta.y, -delta.z);
    ENGINE_FUNCTION(pitch, 19787);
    ENGINE_FUNCTION(roll, 19788);
    ENGINE_FUNCTION(yaw, 19789);
    pitch(&aPlayer, aim.pitch);
    roll(&aPlayer, 0.f);
    yaw(&aPlayer, aim.yaw);
}

void Face(PlayerCharacter& aPlayer, PlayerCamera& aCamera, TESObjectREFR& aTarget)
{
    // A third person camera can keep its own heading after the player's turn.
    aCamera.ForceFirstPerson();
    Turn(aPlayer, Vec(aPlayer.position) + Vec(0, 0, 115),
         Vec(aTarget.position) + Vec(0, 0, Cast<Actor>(&aTarget) ? 85.f : 0.f));
}

std::optional<RayHit> Ray(const Vec& aFrom, const Vec& aTo)
{
    return GameRaycast::CastRay(glm::value_ptr(aFrom), glm::value_ptr(aTo));
}

std::string Obstacle(const RayHit& aHit)
{
    return aHit.Reference ? std::format("{:X} (layer {})", aHit.Reference, aHit.Layer)
                          : std::format("layer {}", aHit.Layer);
}

Vec Across(float aBearing, float aDistance)
{
    const float angle = glm::radians(aBearing);
    return {std::sin(angle) * aDistance, std::cos(angle) * aDistance, 0.f};
}

// No answer means the physics world or this frame's pick is unavailable. An empty reason means clear.
std::optional<std::string> Clearance(const Vec& aFeet, const Vec& aAim, uint32_t aTarget)
{
    const auto head = Ray(aFeet + Vec(0, 0, 20), aFeet + Vec(0, 0, 140));
    if (!head)
        return {};
    if (head->Hit)
        return "no headroom under " + Obstacle(*head);

    const Vec knee = aFeet + Vec(0, 0, 30);
    for (int around = 0; around < 360; around += 45)
    {
        const auto hit = Ray(knee, knee + Across(static_cast<float>(around), 35.f));
        if (!hit)
            return {};
        if (hit->Hit)
            return "no room beside " + Obstacle(*hit);
    }
    const auto sight = Ray(aFeet + Vec(0, 0, 100), aAim);
    if (!sight)
        return {};
    if (sight->Hit && sight->Reference != aTarget && glm::distance(glm::make_vec3(sight->Point), aAim) > 40.f)
        return std::format("{} in the way, {:.0f} from the spot", Obstacle(*sight), sight->Distance);
    return std::string{};
}

Json PlaceBefore(PlayerCharacter& aPlayer, PlayerCamera& aCamera, TESObjectREFR& aTarget, const Json& aRequest)
{
    const Vec target(aTarget.position);
    const Vec aim = target + Vec(0, 0, Cast<Actor>(&aTarget) ? 100.f : 15.f);
    const auto away = Vec(aPlayer.position) - target;
    const float nearest = std::hypot(away.x, away.y) >= 1.f ? glm::degrees(std::atan2(away.x, away.y)) : 180.f;
    const float first = aRequest.value("bearing", nearest);
    const float distance = aRequest.value("distance", 120.f);
    if (!std::isfinite(first) || !std::isfinite(distance) || distance <= 0.f)
        return Failure("need a finite bearing and a positive distance");
    const auto rise = aRequest.contains("rise") ? std::optional(aRequest["rise"].get<float>()) : std::nullopt;

    constexpr auto unavailable = "no clear spot: physics world or ray unavailable";
    std::string blocked;
    for (int step = 0; step < 18; ++step)
    {
        const float bearing = ActionSteer::Bearing(first, step);
        const Vec spot = target + Across(bearing, distance);
        const auto floor = Ray(spot + Vec(0, 0, 150), spot - Vec(0, 0, 600));
        if (!floor)
            return Failure(unavailable);
        const Vec feet(spot.x, spot.y, floor->Point[2]);
        // An actor's body holds a player up only until they slide off.
        const auto why = !floor->Hit                     ? std::optional<std::string>("no floor")
                         : GameRaycast::ActorHit(*floor) ? std::optional("standing on " + Obstacle(*floor))
                         : !ActionSteer::WithinRise(feet.z, target.z, rise)
                             ? std::optional(std::format("{:.0f} above the target", feet.z - target.z))
                             : Clearance(feet, aim, aTarget.formID);
        if (!why)
            return Failure(unavailable);
        if (!why->empty())
        {
            blocked += std::format("{}{:.0f}: {}", blocked.empty() ? "" : "; ", bearing, *why);
            continue;
        }
        aPlayer.SetPosition(NiPoint3(feet + Vec(0, 0, 5)), true);
        Face(aPlayer, aCamera, aTarget);
        return {{"ok", true}, {"bearing", bearing}, {"position", {feet.x, feet.y, feet.z}}};
    }
    return Failure("no clear spot: " + blocked);
}
} // namespace

std::optional<Json> StageView(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand != "first_person" && aCommand != "third_person" && aCommand != "face" && aCommand != "place" &&
        aCommand != "swing_cast" && aCommand != "aim_swing")
        return {};
    if (!Coop::Runtime::Ready())
        return Failure("not in the world yet");
    auto* player = PlayerCharacter::Get();
    auto* camera = PlayerCamera::Get();
    if (!player || !camera)
        return Failure("no player or camera");
    if (aCommand == "aim_swing" || aCommand == "swing_cast")
    {
        if (aCommand == "aim_swing")
        {
            const auto point = PointIn(aRequest.value("point", Json()));
            if (!point)
                return Failure("need an aim point [x, y, z]");
            camera->ForceFirstPerson();
            NiPoint3 eye, direction;
            player->GetEyeVector(eye, direction, false);
            Turn(*player, eye, glm::make_vec3(point->data()));
        }
        return SwingCast(aRequest);
    }
    if (aCommand == "first_person")
        camera->ForceFirstPerson();
    else if (aCommand == "third_person")
        camera->ForceThirdPerson();
    else
    {
        const auto id = aRequest.value("target", 0u);
        auto* target = id ? Cast<TESObjectREFR>(TESForm::GetById(id)) : nullptr;
        const bool explicitSpot = aCommand == "place" && aRequest.contains("position");
        if ((id || !explicitSpot) && (!target || target == player || target->IsDeleted()))
            return Failure("no such target");
        if (explicitSpot)
        {
            const auto at = PointIn(aRequest["position"]);
            if (!at)
                return Failure("need a position [x, y, z]");
            player->SetPosition(NiPoint3(glm::make_vec3(at->data())), true);
        }
        else if (aCommand == "place")
            return PlaceBefore(*player, *camera, *target, aRequest);
        if (target)
            Face(*player, *camera, *target);
    }
    return Json{{"ok", true}};
}
} // namespace TestHarness::Controls
