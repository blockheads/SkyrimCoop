#include <Camera/PlayerCamera.h>
#include <Forms/TESObjectCELL.h>
#include <NetImmerse/NiNode.h>
#include <Play/Runtime.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/Carry.h>
#include <TestHarness/Play/LocalPlay.h>
#include <adapters/Inventory/PlacedItems.h>
#include <cmath>
#include <copy/rules/Representation.h>
#include <game/Game.h>
#include <nlohmann/json.hpp>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

Json Point(const NiPoint3& aPoint)
{
    return {aPoint.x, aPoint.y, aPoint.z};
}

Json ReadCopy(const Coop::Representation& aRow, Coop::SubjectId aId, Coop::WorldId aWorld)
{
    const auto& record = aRow.record;
    Json copy{{"player", static_cast<uint32_t>(record.owner)}, {"ready", aRow.ready}};
    if (!aRow.binding)
        return copy;
    const auto& key = *aRow.binding;
    copy["form"] = key.form;
    copy["registration"] = key.registration;
    copy["model"] = key.model;
    copy["graph"] = key.graph;
    auto* actor = Cast<Actor>(TESForm::GetById(key.form));
    if (!actor || actor->IsDeleted() || actor->IsDisabled())
        return copy;
    copy["position"] = Point(actor->position);
    copy["yaw"] = actor->rotation.z;
    if (const auto* model = actor->GetNiNode())
        copy["root"] = Point(model->world.translate);
    const auto seen = Coop::Runtime::Ports().copies->Observe(aWorld, aId);
    if (seen && seen->key == key)
    {
        const auto& expected = record.actor;
        copy["process"] = seen->process;
        copy["looks"] = seen->looks == expected.looks;
        copy["tints"] = {seen->looks.tints.size(), expected.looks.tints.size()};
        copy["outfit"] = seen->inventory == expected.inventory;
        copy["hands"] = seen->hands == expected.hands;
        copy["state"] = Coop::SameCondition(seen->state, expected.state);
    }
    return copy;
}
} // namespace

void InspectCarry(Json& aRow, Coop::SubjectId aObject)
{
    const auto* player = PlayerCharacter::Get();
    aRow["position"] = Point(player->position);
    aRow["yaw"] = player->rotation.z;
    aRow["pitch"] = player->rotation.x;
    aRow["cell"] = player->parentCell->formID;
    if (auto* camera = PlayerCamera::Get(); camera && camera->cameraNode)
    {
        aRow["eye"] = Point(camera->cameraNode->world.translate);
        aRow["first_person"] = camera->IsFirstPerson();
    }
    const auto target = Coop::Native::Target();
    aRow["target"] = target ? Json(static_cast<uint64_t>(*target)) : Json(nullptr);
    if (const auto pose = Coop::Runtime::Ports().inventory.Grips()->Position(aObject))
        aRow["body"] = {pose->x, pose->y, pose->z};
    if (const auto track = Coop::LocalPlay::ReadBody({aObject}))
    {
        aRow["physics"] = {{"writer", static_cast<uint32_t>(track->writer)},
                           {"action", static_cast<uint64_t>(track->latest.action)},
                           {"tick", track->latest.tick},
                           {"rest", track->resting}};
    }
    if (auto* physics = Coop::Runtime::Ports().physics)
        if (const auto read = physics->Inspect(aObject); read && read->sample.parts.size() == 1)
        {
            const auto& body = read->sample.parts.front();
            const auto& r = body.rotation;
            aRow["rotation"] = {r.x, r.y, r.z, r.w};
            aRow["speed"] = std::hypot(body.linear.x, body.linear.y, body.linear.z);
            aRow["turn_speed"] = std::hypot(body.angular.x, body.angular.y, body.angular.z);
        }
    aRow["copies"] = Json::array();
    if (const auto view = Coop::LocalPlay::ActorStatus())
        for (const auto& [id, row] : view->actors)
            if (row.record.owner != view->here && row.record.player)
                aRow["copies"].push_back(ReadCopy(row, id, view->world));
}
} // namespace TestHarness
