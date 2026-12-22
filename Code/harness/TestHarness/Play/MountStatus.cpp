#include <Camera/PlayerCamera.h>
#include <Forms/TESNPC.h>
#include <Functions/Forms.h>
#include <Havok/bhkCharacterController.h>
#include <Havok/bhkCollision.h>
#include <Interface/CrosshairPickData.h>
#include <Memory.h>
#include <Misc/BSFixedString.h>
#include <Misc/BSString.h>
#include <MovementControl.h>
#include <NetImmerse/NiNode.h>
#include <Play/Runtime.h>
#include <RTTI.h>
#include <TES.h>
#include <TestHarness/Play/BodyReads.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/MountStatus.h>
#include <adapters/Mounts/NativeRide.h>
#include <copy/rules/Population.h>
#include <cstddef>
#include <game/Game.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

Json Point(const NiPoint3& aPoint)
{
    return {aPoint.x, aPoint.y, aPoint.z};
}

Coop::Native::Reference Resolve(const Coop::CopyView& aView, const Coop::Representation& aRow)
{
    const auto body = aRow.record.actor.body;
    uint32_t form{};
    if (aRow.binding && aRow.binding->body == body && aRow.binding->world == aView.world)
        form = aRow.binding->form;
    else if (aView.here == aView.host && !aRow.record.player &&
             Coop::NpcSubject(static_cast<uint32_t>(body.actor)) == body.actor)
        form = static_cast<uint32_t>(body.actor);
    auto* actor = form ? Cast<Actor>(TESForm::GetById(form)) : nullptr;
    if (!actor || actor->IsDeleted() || actor->IsDisabled())
        return {};
    return {actor->GetHandle().handle.iBits, actor, form};
}

// Query 24716 through the installed prompt hook. BSString has an engine-only destructor.
bool RidePrompt(Actor& aHorse)
{
    auto* base = Cast<TESNPC>(aHorse.baseForm);
    if (!base)
        return false;
    ENGINE_FUNCTION(prompt, 24716);
    POINTER_SKYRIMSE(Setting, s_ride, 377833);
    const auto* ride = reinterpret_cast<const char*>(s_ride.Get()->data);
    alignas(BSString) std::byte storage[sizeof(BSString)];
    auto* text = std::construct_at(reinterpret_cast<BSString*>(storage));
    const bool offered = prompt(base, &aHorse, text);
    const auto* data = text->AsAscii();
    const bool matches = offered && data && std::string_view(data).starts_with(ride ? ride : "Ride");
    if (data)
        Memory::Free(const_cast<char*>(data));
    return matches;
}

// Read paired distances in Python. A slide, a camera turn and rigid motion preserve every distance.
Json Feet(NiNode& aRoot)
{
    // The vanilla horse names its right front hoof differently from its left.
    static const BSFixedString hooves[] = {"HorseLFrontHoof", "HorseFrontRLegFrontHoof", "HorseLRearHoof",
                                           "HorseRRearHoof"};
    Json feet = Json::object();
    for (const auto& name : hooves)
        if (const auto* hoof = aRoot.GetByName(name))
            feet[name.AsAscii()] = Point(hoof->world.translate);
    return feet;
}

Json Body(Actor& aActor)
{
    auto* model = aActor.GetNiNode();
    return {{"form", aActor.formID},
            {"handle", aActor.GetHandle().handle.iBits},
            {"position", Point(aActor.position)},
            {"root", model ? Point(model->world.translate) : Json(nullptr)},
            {"paired", aActor.InPairClip()},
            {"changing", (aActor.flags2 & Actor::GETTING_ON_OFF_MOUNT) != 0},
            {"dead", aActor.IsDead()}};
}

// 20312 can install on either rider root. Count the live chains independently of link bookkeeping.
unsigned Controllers(NiAVObject* apRoot)
{
    unsigned count{};
    for (auto* item = apRoot ? apRoot->controllers : nullptr; item; item = item->next)
        if (Coop::Native::Riding::IsSyncController(*item))
            ++count;
    return count;
}

Json Rider(const Coop::MountPort& aPort, Coop::WorldId aWorld, Coop::ActorLife aHorse, Coop::ActorLife aBody,
           Actor& aActor, const Actor& aMount, std::optional<Coop::Saddle>& aLast)
{
    const auto seen = aPort.Observe(aWorld, aBody, aHorse);
    const auto link = Coop::Native::HeldBy(&aActor);
    auto row = Body(aActor);
    row["life"] = static_cast<uint32_t>(aBody.life);
    row["interaction"] = link != nullptr;
    row["rider"] = link ? link->actorHandle : 0;
    row["target"] = link ? link->targetHandle : 0;
    row["sit"] = aActor.actorState.GetSitSleepState();
    row["collides"] = aActor.CapsuleCollides();
    const auto* capsule = Bodies::Controller(aActor);
    row["grounded"] = capsule && capsule->state == bhkCharacterController::kOnGround;
    if (const auto* mount = Bodies::Controller(aMount); mount && capsule)
    {
        uint32_t first{}, second{};
        capsule->GetCollisionFilterInfo(first);
        mount->GetCollisionFilterInfo(second);
        const auto* copies = static_cast<const Coop::Native::ActorCopies*>(Coop::Runtime::Ports().copies);
        row["passes_horse"] = copies && copies->PassThrough(first, second);
        row["combined_radii"] = (capsule->radius + mount->radius) * cHavokToGame;
    }
    row["pose"] = seen.seatedPose;
    row["pending"] = seen.pending;
    row["nodes"] = seen.nodes.has_value();
    row["serial"] = seen.link ? seen.link->serial : 0;
    row["slot"] = seen.slot ? seen.slot->serial : 0;
    row["adopted"] = seen.soloSeat;
    row["controller"] = seen.controller.has_value();
    auto* third = aActor.Get3D1(false);
    auto* first = aActor.Get3D1(true);
    row["third_controllers"] = Controllers(third);
    row["first_controllers"] = first != third ? Controllers(first) : 0;
    row["graph"] = seen.graph.has_value();
    row["installed"] = seen.nodes && seen.link && seen.controller == Coop::Saddle{*seen.link, *seen.nodes} &&
                       seen.graph == seen.controller;
    // Keep only value identities so a post-detach read can still see outstanding work.
    if (seen.controller || seen.graph)
        aLast = seen.controller ? seen.controller : seen.graph;
    row["readers"] = aLast && aLast->link.world == aWorld && aLast->link.horse == aHorse && aLast->link.rider == aBody
                         ? aPort.Readers(*aLast)
                         : 0;
    return row;
}
} // namespace

Json MountStatus(uint64_t aHorse)
{
    const auto view = Coop::LocalPlay::ActorStatus();
    const auto* port = Coop::Runtime::Ports().mounts;
    if (!port || !view)
        return {{"ok", false}, {"error", "mount port or local session unavailable"}};
    const auto it = view->actors.find(Coop::SubjectId{aHorse});
    if (it == view->actors.end() || it->second.record.player)
        return {{"ok", false}, {"error", "unknown horse subject"}};
    const auto ref = Resolve(*view, it->second);
    auto* horse = ref.Get();
    auto* player = PlayerCharacter::Get();
    if (!horse || !horse->IsMount() || !player)
        return {{"ok", false}, {"error", "missing native horse or player"}};

    const auto body = it->second.record.actor.body;
    const auto slot = Coop::Native::HeldBy(horse);
    auto mount = Body(*horse);
    mount["life"] = static_cast<uint32_t>(body.life);
    mount["interaction"] = slot != nullptr;
    mount["driver"] = slot ? slot->actorHandle : 0;
    mount["target"] = slot ? slot->targetHandle : 0;
    mount["steering"] = horse->movementDrivenControl && horse->movementDrivenControl->playerControl;
    mount["yaw"] = horse->rotation.z;
    mount["played"] = 0;
    for (const auto& graph : Coop::LocalPlay::Played())
        if (graph.actor.world == view->world && graph.actor.body == body && graph.actor.form == horse->formID)
        {
            mount["played"] = graph.tick;
            mount["graph"] = graph.actor.graph;
        }
    if (auto* root = horse->GetNiNode(); root && !(root->flags & (NiAVObject::kNotVisible | NiAVObject::kHidden)))
        mount["feet"] = Feet(*root);

    static std::optional<Coop::Saddle> s_local;
    static std::optional<Coop::Saddle> s_copy;
    Json riders = Json::object();
    riders[std::to_string(static_cast<uint32_t>(view->here))] =
        Rider(*port, view->world, body, view->local, *player, *horse, s_local);
    for (const auto& [id, row] : view->actors)
    {
        if (!row.record.player || row.record.owner == view->here)
            continue;
        const auto copy = Resolve(*view, row);
        if (auto* actor = copy.Get())
            riders[std::to_string(static_cast<uint32_t>(row.record.owner))] =
                Rider(*port, view->world, body, row.record.actor.body, *actor, *horse, s_copy);
    }
    const auto* pick = CrosshairPickData::Get();
    const auto target = pick && pick->targetHandle ? TESObjectREFR::FormIdByHandle(pick->targetHandle) : 0;
    Json result{{"ok", true},
                {"world", static_cast<uint64_t>(view->world)},
                {"horse", std::move(mount)},
                {"player", static_cast<uint32_t>(view->here)},
                {"riders", std::move(riders)},
                {"target", target},
                {"ride_prompt", target == horse->formID && RidePrompt(*horse)}};
    if (auto* camera = PlayerCamera::Get(); camera && camera->cameraNode)
    {
        result["eye"] = Point(camera->cameraNode->world.translate);
        result["first_person"] = camera->IsFirstPerson();
        result["mount_camera"] = camera->state && camera->state->id == TESCameraState::kMount;
    }
    return result;
}
} // namespace TestHarness
