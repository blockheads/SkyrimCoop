#include <AI/AIProcess.h>
#include <Actor.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/Actor.h>
#include <Functions/References.h>
#include <Havok/bhkCharacterController.h>
#include <Misc/MiddleProcess.h>
#include <adapters/Actors/Places.h>
#include <movement/MovementTypes.h>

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

Location PlaceOf(const Actor& aActor)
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

NiPoint3 PointOf(const Location& aPlace)
{
    return {aPlace.x, aPlace.y, aPlace.z};
}
} // namespace Coop::Native
