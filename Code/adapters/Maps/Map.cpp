#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/Actor.h>
#include <Functions/References.h>
#include <PlayerCharacter.h>
#include <RuntimeVersion.h>
#include <ScopedSet.h>
#include <adapters/Maps/Map.h>

namespace Coop::Native
{
namespace
{
thread_local uint32_t s_writing{};

TESObjectREFR* Site(uint32_t aId)
{
    auto* form = TESForm::GetById(aId);
    if (!form || form->formType != FormType::Reference || form->IsTemporary() || form->IsDeleted())
        return nullptr;
    return static_cast<TESObjectREFR*>(form);
}

Discovery Flags(uint32_t aId, const MapMarkerData* apData)
{
    ENGINE_FUNCTION(visible, 12952);
    ENGINE_FUNCTION(travel, 12954);
    return {aId, visible(apData), travel(apData)};
}
} // namespace

std::optional<MarkerEvent> Map::Change(const TESForm* apForm, uint32_t aFlags, const void* apCaller)
{
    if (aFlags != TESObjectREFR::CHANGE_REFR_EXTRA_GAME_ONLY || !apForm ||
        apForm->formType != FormType::Reference || apForm->formID == s_writing)
        return {};
    static const auto* const update = VersionDbPtr<uint8_t>(40750).Get();
    return MarkerEvent{apForm->formID, update && SkyrimRuntime::DiscoveryReturn &&
                                           apCaller == update + SkyrimRuntime::DiscoveryReturn};
}

std::optional<Discovery> Map::ReadMarker(uint32_t aReference) const
{
    ENGINE_FUNCTION(data, 20219);
    auto* ref = Site(aReference);
    if (const auto* marker = ref ? data(ref) : nullptr)
        return Flags(aReference, marker);
    return {};
}

bool Map::SetMarker(Discovery aPlace)
{
    ENGINE_FUNCTION(data, 20219);
    auto* ref = Site(aPlace.reference);
    auto* marker = ref ? data(ref) : nullptr;
    if (!marker)
        return false;
    if (Flags(aPlace.reference, marker) == aPlace)
        return true;
    // The two native bit setters preserve all unrelated marker data. Only the discovering game
    // runs Skyrim's location event and HUD notification.
    ENGINE_FUNCTION(visible, 12953);
    ENGINE_FUNCTION(travel, 12955);
    visible(marker, aPlace.visible);
    travel(marker, aPlace.fastTravel);
    const ScopedSet writing(s_writing, aPlace.reference);
    ref->MarkChanged(TESObjectREFR::CHANGE_REFR_EXTRA_GAME_ONLY);
    return true;
}

std::optional<MapPoint> Map::Pin() const
{
    const auto* player = PlayerCharacter::Get();
    if (!player)
        return {};
    uint32_t handle = player->playerMapMarker;
    if (!handle || handle == *TESObjectREFR::GetNullHandle())
        return {};
    ENGINE_FUNCTION(lookup, 17201);
    TESObjectREFR* ref{};
    lookup(handle, ref);
    if (!ref)
        return {};
    std::optional<MapPoint> pin;
    if (const auto* space = ref->GetWorldSpace())
        pin = MapPoint{space->formID, ref->position.x, ref->position.y, ref->position.z};
    ref->handleRefObject.DecRefHandle();
    return pin;
}

bool Map::SetPin(const std::optional<MapPoint>& aPin)
{
    auto* player = PlayerCharacter::Get();
    if (!player)
        return false;
    if (!aPin)
    {
        ENGINE_FUNCTION(remove, 40536);
        if (player->playerMapMarker && player->playerMapMarker != *TESObjectREFR::GetNullHandle())
            remove(player);
        return true;
    }
    auto* form = TESForm::GetById(aPin->world);
    if (!form || form->formType != FormType::WorldSpace || form->IsTemporary() || form->IsDeleted())
        return false;
    ENGINE_FUNCTION(persistent, 20528);
    if (!persistent(static_cast<TESWorldSpace*>(form)))
        return false;
    if (Pin() != aPin)
    {
        ENGINE_FUNCTION(place, 40535);
        NiPoint3 point(glm::vec3(aPin->x, aPin->y, aPin->z));
        place(player, &point, form);
    }
    return true;
}

std::optional<uint32_t> Map::Space(SubjectId aCell) const
{
    if (aCell == SubjectId{} || aCell >= SubjectId{0xff000000})
        return {};
    const auto* form = TESForm::GetById(static_cast<uint32_t>(aCell));
    if (!form || form->formType != FormType::Cell || form->IsDeleted())
        return {};
    const auto* cell = static_cast<const TESObjectCELL*>(form);
    if (cell->IsInterior())
        return 0;
    if (cell->worldspace)
        return cell->worldspace->formID;
    return {};
}
} // namespace Coop::Native
