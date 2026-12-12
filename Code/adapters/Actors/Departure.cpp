#include <DynamicPersistence.h>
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
    // As for native travel, look up the cell record by coordinates. This does not attach the grid.
    auto* cell = world->LoadCell(static_cast<int32_t>(std::floor(aPlace.x / 4096.f)),
                                 static_cast<int32_t>(std::floor(aPlace.y / 4096.f)));
    int32_t x{}, y{};
    return cell && !cell->IsDeleted() && cell->worldspace == world && cell->GetGrid(x, y) &&
                   GeneratedCell(space, x, y) == aPlace.cell
               ? cell
               : nullptr;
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
    if (!aDeparture.place)
        return;
    auto* manager = BGSDynamicPersistenceManager::Get();
    if (!manager)
        return;
    const auto& at = *aDeparture.place;
    auto* cell = LastCell(at);
    if (!cell || actor->IsDeleted())
        return;
    if (actor->parentCell == cell && std::hypot(actor->position.x - at.x, actor->position.y - at.y,
                                                actor->position.z - at.z) < 64.f)
        return;

    // As in copy-lifecycle.md, add an owner beside any quest alias before leaving the grid.
    // 12059 can report "last owner" even without an ExtraPromotedRef. Never demote a refusal.
    if (!m_promoted.contains(aEntry.handle))
    {
        if (!manager->Promote(actor, actor) || !actor->extraData.Contains(ExtraDataType::PromotedRef))
            return;
        m_promoted.emplace(aEntry.handle, aEntry.Original());
    }
    actor->MoveTo(cell, NiPoint3(glm::vec3(at.x, at.y, at.z)));
}

void ActorCopies::ReleasePromotions(bool aReplaced)
{
    if (!aReplaced)
        if (auto* manager = BGSDynamicPersistenceManager::Get())
            for (const auto& [handle, held] : m_promoted)
            {
                const Reference ref(handle, held.identity, held.form);
                if (auto* actor = ref.Get(); actor && actor->extraData.Contains(ExtraDataType::PromotedRef))
                    manager->Demote(actor, actor);
            }
    m_promoted.clear();
}
} // namespace Coop::Native
