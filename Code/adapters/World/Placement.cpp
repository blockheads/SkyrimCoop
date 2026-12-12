#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/References.h>
#include <RTTI.h>
#include <TES.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/World/WorldRefs.h>

namespace Coop::Native
{
std::optional<SpawnPoint> WorldRefs::SpawnLocation(ActorLife aBody, bool aHere, uint32_t aBase)
{
    const auto* base = TESForm::GetById(aBase);
    if (!base || base->IsTemporary() || base->IsDeleted() || (base->formType != FormType::Npc && !ItemBase(base)))
        return {};
    const auto player = aHere ? Reference(ActorSource{}) : m_actors.ResolveBody(aBody);
    auto* actor = player.Get();
    const auto* cell = actor ? actor->GetParentCellEx() : nullptr;
    if (!cell || !cell->IsFullyLoaded())
        return {};
    DropSite site;
    if (cell->worldspace)
        site.world = cell->worldspace->formID;
    else
        site.cell = cell->formID;
    site.position = {actor->position.x, actor->position.y, actor->position.z};
    site.rotation = {0, 0, actor->rotation.z};
    return SpawnPoint{site, base->formType == FormType::Npc};
}

void WorldRefs::MoveNpc(const ActorSource& aActor, ObjectAddress aMarker, const NpcMove& aMove)
{
    if (!aActor.handle)
        return;
    const Reference source(aActor);
    const HeldObject marker(aMarker);
    auto* actor = source.Get();
    auto* ref = marker.Get();
    auto* cell = ref ? ref->GetParentCellEx() : nullptr;
    if (!actor || actor == PlayerCharacter::Get() || actor->IsDead() || !cell || !cell->IsFullyLoaded() ||
        ref->IsDeleted())
        return;
    auto at = ref->position;
    at.x += aMove.offset[0];
    at.y += aMove.offset[1];
    at.z += aMove.offset[2];
    const auto angles = aMove.rotate ? ref->rotation : actor->rotation;
    ENGINE_FUNCTION(move, 56626);
    move(actor, *TESObjectREFR::GetNullHandle(), cell, cell->worldspace, at, angles);
}

void WorldRefs::SpawnNpc(uint32_t aBase, const DropSite& aSite)
{
    auto* manager = ModManager::Get();
    auto* npc = Cast<TESNPC>(TESForm::GetById(aBase));
    auto* cell = aSite.cell ? Cast<TESObjectCELL>(TESForm::GetById(aSite.cell)) : nullptr;
    auto* world = aSite.world ? Cast<TESWorldSpace>(TESForm::GetById(aSite.world)) : nullptr;
    if (!manager || !npc || (!cell && !world))
        return;
    ENGINE_FUNCTION(create, 13723);
    NiPoint3 position(glm::vec3(aSite.position[0], aSite.position[1], aSite.position[2]));
    NiPoint3 rotation(glm::vec3(aSite.rotation[0], aSite.rotation[1], aSite.rotation[2]));
    uint32_t handle{}, noRoom{};
    create(manager, handle, npc, &position, &rotation, cell, world, nullptr, 0, reinterpret_cast<uintptr_t>(&noRoom),
           0, 1);
}
} // namespace Coop::Native
