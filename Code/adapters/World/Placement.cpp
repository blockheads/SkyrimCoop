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
#include <spdlog/spdlog.h>

namespace Coop::Native
{
bool WorldRefs::LeveledNpc(uint32_t aForm)
{
    const auto* form = TESForm::GetById(aForm);
    return form && form->formType == FormType::LeveledCharacter;
}

std::optional<SpawnPoint> WorldRefs::SpawnLocation(ActorLife aBody, bool aHere, uint32_t aBase)
{
    const auto* base = TESForm::GetById(aBase);
    if (!base || base->IsTemporary() || base->IsDeleted() || (base->formType != FormType::Npc && !ItemBase(base) && !Placeable(*base)))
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
    return SpawnPoint{site, ItemBase(base)};
}

bool WorldRefs::MoveNpc(const ActorSource& aActor, const MoveMarker& aMarker, const NpcMove& aMove)
{
    if (!aActor.handle)
        return false;
    const Reference source(aActor);
    auto* actor = source.Get();
    if (!actor || actor == PlayerCharacter::Get() || actor->IsDead())
        return false;

    const auto place = [&](TESObjectREFR* ref) {
        auto* cell = ref ? ref->GetParentCellEx() : nullptr;
        if (!cell || !cell->IsFullyLoaded() || ref->IsDeleted())
            return false;
        auto at = ref->position;
        at.x += aMove.offset[0];
        at.y += aMove.offset[1];
        at.z += aMove.offset[2];
        const auto angles = aMove.rotate ? ref->rotation : actor->rotation;
        ENGINE_FUNCTION(move, 56626);
        move(actor, *TESObjectREFR::GetNullHandle(), cell, cell->worldspace, at, angles);
        return true;
    };
    if (const auto* object = std::get_if<ObjectAddress>(&aMarker))
    {
        const HeldObject held(*object);
        return place(held.Get());
    }
    const auto* local = std::get_if<ActorSource>(&aMarker);
    const auto target = local ? Reference(*local) : m_actors.ResolveBody(std::get<ActorLife>(aMarker));
    return place(target.Get());
}

void WorldRefs::Refused(const WorldCommand& aCommand)
{
    spdlog::warn("Console: refused operation {} on {:08X} for player {:X}, life {}", static_cast<int>(aCommand.op),
                 aCommand.form, static_cast<uint64_t>(aCommand.player.actor),
                 static_cast<uint64_t>(aCommand.player.life));
}

void WorldRefs::PlaceBlast(const ScriptBlast& aBlast)
{
    // 13723 places any base: only this game's own explosion record goes through its EXPL branch.
    const auto* base = TESForm::GetById(aBlast.base);
    if (base && base->formType == FormType::Explosion)
        Spawn(aBlast.base, aBlast.site);
}

void WorldRefs::Spawn(uint32_t aBase, const DropSite& aSite)
{
    auto* manager = ModManager::Get();
    auto* base = TESForm::GetById(aBase);
    auto* cell = aSite.cell ? Cast<TESObjectCELL>(TESForm::GetById(aSite.cell)) : nullptr;
    auto* world = aSite.world ? Cast<TESWorldSpace>(TESForm::GetById(aSite.world)) : nullptr;
    if (!manager || !base || (!cell && !world))
        return;
    ENGINE_FUNCTION(create, 13723);
    NiPoint3 position(glm::vec3(aSite.position[0], aSite.position[1], aSite.position[2]));
    NiPoint3 rotation(glm::vec3(aSite.rotation[0], aSite.rotation[1], aSite.rotation[2]));
    uint32_t handle{}, noRoom{};
    create(manager, handle, base, &position, &rotation, cell, world, nullptr, 0, reinterpret_cast<uintptr_t>(&noRoom),
           0, 1);
}
} // namespace Coop::Native
