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
    if (actor->IsDisabled())
        return {.disabled = true};
    // A placed quest role continues to name the local reference after its copy retires.
    if (!actor->extraData.Contains(ExtraDataType::AliasInstanceArray))
        return {};
    const auto& at = actor->position;
    const auto* cell = actor->parentCell;
    SubjectId key{};
    if (cell && !cell->IsTemporary())
        key = SubjectId{cell->formID};
    else if (const auto* world = actor->GetWorldSpace())
        key = Exterior(world->formID, at.x, at.y);
    if (key == SubjectId{} || !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z))
        return {};
    return {false, Location{key, at.x, at.y, at.z}};
}

void ActorCopies::FollowDeparture(const Entry& aEntry, const NpcDeparture& aDeparture)
{
    const auto ref = aEntry.Resolve();
    auto* actor = ref.Get();
    if (!actor || actor->IsTemporary() || actor->formID == 0x14)
        return;
    if (aDeparture.disabled)
    {
        // Never delete a plugin reference. Actor::DisableImpl can queue behind a newer enable.
        ENGINE_FUNCTION(disable, 19801);
        if (!actor->IsDisabled())
            disable(actor);
        return;
    }
    // Ownership remains entirely with the plugin, Skyrim or the guest journal.
    if (!aDeparture.place || !actor->IsPersistent() || actor->IsStillLoading())
        return;
    const auto& at = *aDeparture.place;
    auto* cell = LastCell(at);
    if (!cell || actor->IsDeleted())
        return;
    if (actor->parentCell == cell && std::hypot(actor->position.x - at.x, actor->position.y - at.y,
                                                actor->position.z - at.z) < 64.f)
        return;

    actor->MoveTo(cell, NiPoint3(glm::vec3(at.x, at.y, at.z)));
}
} // namespace Coop::Native
