#include <ExtraData/ExtraDataList.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/References.h>
#include <RTTI.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <cmath>

namespace Coop::Native
{
namespace
{
SubjectId Exterior(uint32_t aWorld, float aX, float aY)
{
    const float x = std::floor(aX / 4096.f);
    const float y = std::floor(aY / 4096.f);
    if (!(x >= INT16_MIN && x <= INT16_MAX && y >= INT16_MIN && y <= INT16_MAX))
        return {};
    return GeneratedCell(aWorld, static_cast<int32_t>(x), static_cast<int32_t>(y));
}

TESObjectCELL* LastCell(const Location& aPlace)
{
    if (!std::isfinite(aPlace.x) || !std::isfinite(aPlace.y) || !std::isfinite(aPlace.z))
        return nullptr;
    const auto space = static_cast<uint32_t>(static_cast<uint64_t>(aPlace.cell) >> 32);
    if (!space)
    {
        if (aPlace.cell == SubjectId{} || aPlace.cell >= SubjectId{0xff000000})
            return nullptr;
        auto* cell = Cast<TESObjectCELL>(TESForm::GetById(static_cast<uint32_t>(aPlace.cell)));
        return cell && !cell->IsDeleted() ? cell : nullptr;
    }
    if (Exterior(space, aPlace.x, aPlace.y) != aPlace.cell)
        return nullptr;
    auto* world = Cast<TESWorldSpace>(TESForm::GetById(space));
    if (!world || world->IsTemporary() || world->IsDeleted())
        return nullptr;
    // 37313 chooses the exterior grid from worldspace and position. Give 56626
    // the existing persistent cell for that world, without loading a grid cell here.
    ENGINE_FUNCTION(persistent, 20528);
    auto* cell = persistent(world);
    return cell && !cell->IsDeleted() && cell->worldspace == world ? cell : nullptr;
}
} // namespace

NpcDeparture ActorCopies::Departure(const ActorSource& aSource) const
{
    const Reference ref(aSource);
    const auto* actor = ref.Get();
    if (!actor)
    {
        const auto* gone = Cast<Actor>(TESForm::GetById(aSource.form));
        return {.disabled = gone && gone->IsDeleted()};
    }
    LeavingActor seen{.disabled = actor->IsDisabled(),
                      .questRole = actor->extraData.Contains(ExtraDataType::AliasInstanceArray)};
    const auto& at = actor->position;
    const auto* cell = actor->parentCell;
    SubjectId key{};
    if (cell && !cell->IsTemporary())
        key = SubjectId{cell->formID};
    else if (const auto* world = actor->GetWorldSpace())
        key = Exterior(world->formID, at.x, at.y);
    if (key != SubjectId{} && std::isfinite(at.x) && std::isfinite(at.y) && std::isfinite(at.z))
        seen.place = Location{key, at.x, at.y, at.z};
    return DepartureOf(seen);
}

void ActorCopies::FollowDeparture(const Entry& aEntry, const NpcDeparture& aDeparture)
{
    const auto ref = aEntry.Resolve();
    auto* actor = ref.Get();
    if (!actor)
        return;
    const DepartedCopy copy{.temporary = actor->IsTemporary(),
                            .player = actor->formID == 0x14,
                            .disabled = actor->IsDisabled(),
                            .persistent = actor->IsPersistent(),
                            .loading = actor->IsStillLoading()};
    const auto step = DecideLeave(copy, aDeparture);
    if (step == LeaveStep::Disable)
    {
        // Never delete a plugin reference. Actor::DisableImpl can queue behind a newer enable.
        ENGINE_FUNCTION(disable, 19801);
        disable(actor);
    }
    if (step != LeaveStep::Move || !aDeparture.place)
        return;
    const auto& at = *aDeparture.place;
    auto* cell = LastCell(at);
    if (!cell || actor->IsDeleted())
        return;
    const auto& here = actor->position;
    if (AwayFrom(actor->parentCell == cell, {{}, here.x, here.y, here.z}, at))
        actor->MoveTo(cell, NiPoint3(glm::vec3(at.x, at.y, at.z)));
}
} // namespace Coop::Native
