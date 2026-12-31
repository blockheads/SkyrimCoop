#include <Forms/BGSLocation.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/References.h>
#include <Interface/Menus/MapMenu.h>
#include <Interface/PartyMarkerLabel.h>
#include <Interface/UI.h>
#include <NetImmerse/NiCamera.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <adapters/Actors/HeldRef.h>
#include <adapters/Actors/Places.h>
#include <adapters/Maps/Map.h>
#include <adapters/Maps/Movie.h>
#include <algorithm>
#include <spdlog/spdlog.h>
#include <string_view>

namespace Coop::Native
{
using namespace Movie;
namespace
{
bool AttachLayer(GFxMovie& aMovie, const std::string& aParent)
{
    Value depth;
    if (!aMovie.Invoke((aParent + ".getNextHighestDepth").c_str(), &depth.data, nullptr, 0) ||
        (depth.data.type & GFxValue::kTypeMask) != GFxValue::kNumber)
        return false;
    const GFxValue args[]{String("SkyrimCoopPartyMarkers"), Number(depth.data.value.number + 1)};
    Value layer;
    return aMovie.Invoke((aParent + ".createEmptyMovieClip").c_str(), &layer.data, args, 2);
}

bool AttachPin(GFxMovie& aMovie, const std::string& aLayer, const std::string& aName, std::size_t aDepth)
{
    const GFxValue args[]{String("PlayerSetMarker"), String(aName.c_str()), Number(static_cast<double>(aDepth))};
    Value marker;
    return aMovie.Invoke((aLayer + ".attachMovie").c_str(), &marker.data, args, 3);
}

TESWorldSpace* Outside(const PartyMarker& aMarker, NiPoint3& aPoint)
{
    if (aMarker.at.space)
    {
        auto* form = TESForm::GetById(aMarker.at.space);
        return form && form->formType == FormType::WorldSpace ? static_cast<TESWorldSpace*>(form) : nullptr;
    }

    // Inside, the location (or a parent location) names the exterior marker. Pin it only for this read.
    auto* form = TESForm::GetById(static_cast<uint32_t>(aMarker.at.place.cell));
    if (!form || form->formType != FormType::Cell)
        return nullptr;
    ENGINE_FUNCTION(location, 18905);
    const auto* player = PlayerCharacter::Get();
    auto* current = player && player->parentCell == form ? player->locationForm : nullptr;
    auto* place = current ? current : location(static_cast<TESObjectCELL*>(form));
    auto* entry = place ? Cast<BGSLocation>(place) : nullptr;
    for (unsigned i = 0; entry && i < 32; ++i, entry = entry->pParent)
    {
        const uint32_t handle = entry->worldLocMarker;
        if (!handle || handle == *TESObjectREFR::GetNullHandle())
            continue;
        const HeldRef held(handle);
        auto* ref = held.Get();
        if (!ref)
            continue;
        auto* world = ref->GetWorldSpace();
        aPoint = ref->position;
        if (world)
            return world;
    }
    return nullptr;
}

std::optional<NiPoint3> Project(const PartyMarker& aMarker, const MapMenu& aMenu)
{
    auto point = PointOf(aMarker.at.place);
    if (aMenu.localMapShown)
        return aMarker.localMap ? std::optional{point} : std::nullopt;
    if (!aMenu.worldSpace)
        return {};
    auto* world = Outside(aMarker, point);
    const auto* parent = world;
    for (unsigned depth = 0; parent && depth < 32; ++depth, parent = parent->parentWorld)
    {
        if (parent == aMenu.worldSpace)
        {
            ENGINE_FUNCTION(adjust, 20496);
            adjust(world, &point, false);
            return point;
        }
    }
    return {};
}
} // namespace

void Map::Show(const PartyMarkers& aMarkers)
{
    const auto previous = m_view.Read();
    if (!previous)
        return;
    const bool same = std::ranges::equal(previous->members, aMarkers, [](const auto& a, const auto& b) {
        return a.first == b.first && a.second.name == b.second.name;
    });
    if (!same)
        ++m_labels;
    m_view.Publish(std::make_shared<const Overlay>(Overlay{aMarkers, m_labels}));
}

void Map::Clear()
{
    m_view.Detach();
    m_slots.store(CompassSlots{});
}

void Map::Attach()
{
    m_view.Reset();
}

void Map::Opening(UI& aUi, IMenu& aMenu)
{
    if (!m_failedLayers && !m_failedHud)
        return;
    const auto* key = aUi.LookupMenuNameByInstance(&aMenu);
    const auto* name = key ? key->AsAscii() : nullptr;
    if (!name)
        return;
    if (std::string_view(name) == "MapMenu")
        m_failedLayers = 0;
    else if (std::string_view(name) == "HUD Menu")
        m_failedHud = false;
}

void Map::Erase(GFxMovie& aMovie, const std::string& aLayer)
{
    aMovie.Invoke((aLayer + ".removeMovieClip").c_str(), nullptr, nullptr, 0);
    m_layer.clear();
    m_clips.clear();
}

const char* Map::Build(GFxMovie& aMovie, const std::string& aParent, const std::string& aLayer, const Overlay& aView)
{
    m_layer.clear();
    m_clips.clear();
    if (!AttachLayer(aMovie, aParent) || !Read(aMovie, aLayer + "._visible"))
        return "MarkerContainer";
    m_layer = aLayer;
    for (const auto& [player, marker] : aView.members)
    {
        const auto name = "Player" + std::to_string(static_cast<uint32_t>(player));
        auto path = aLayer;
        path += '.';
        path += name;
        if (!AttachPin(aMovie, aLayer, name, m_clips.size() + 1) || !Read(aMovie, path + "._visible"))
            return "PlayerSetMarker";
        Set(aMovie, path + "._visible", Boolean(false));
        Set(aMovie, path + ".enabled", Boolean(false));
        Set(aMovie, path + ".hitTestDisable", Boolean(true));
        SetPartyMarkerLabel(aMovie, path, marker.name);
        m_clips.push_back({path + "._visible", path + "._x", path + "._y"});
    }
    m_drawn = aView.labels;
    return nullptr;
}

std::optional<std::pair<double, double>> Map::Locate(Clip& aClip, const PartyMarker& aMarker, const MapMenu& aMenu,
                                                     NiCamera* apCamera)
{
    const auto world = aMenu.worldSpace ? aMenu.worldSpace->formID : 0;
    // Panning changes the camera every draw. Only a move or map change needs a new world point.
    if (aClip.world != world || aClip.source != aMarker.at || aClip.sameSpace != aMarker.localMap)
    {
        aClip.point = Project(aMarker, aMenu);
        aClip.world = world;
        aClip.source = aMarker.at;
        aClip.sameSpace = aMarker.localMap;
    }
    NiPoint3 screen;
    if (apCamera && aClip.point && apCamera->WorldPtToScreenPt3(*aClip.point, screen) && screen.z >= 0 &&
        screen.x >= 0 && screen.x <= 1 && screen.y >= 0 && screen.y <= 1)
        return std::pair{static_cast<double>(screen.x), static_cast<double>(1.f - screen.y)};
    return {};
}

void Map::Draw(MapMenu& aMenu)
{
    if (!aMenu.uiMovie)
        return;
    auto& movie = *aMenu.uiMovie;
    const auto view = m_view.Pin();
    const bool empty = !view || view->members.empty();
    if (empty && m_layer.empty())
        return;
    const bool local = aMenu.localMapShown;
    const std::string root = local ? "_root.WorldMap.LocalMapMenu.IconDisplay" : "_root.WorldMap";
    const auto parent = root + ".MarkerContainer";
    const auto layer = parent + ".SkyrimCoopPartyMarkers";
    if (!m_layer.empty() && (empty || m_layer != layer || view->labels != m_drawn))
        Erase(movie, m_layer);
    const unsigned bit = local ? 2u : 1u;
    if (empty || (m_failedLayers.load() & bit) || !(local ? aMenu.localMapControlsReady : aMenu.controlsReady))
        return;
    const auto width = Read(movie, root + ".MapWidth").value_or(0);
    const auto height = Read(movie, root + ".MapHeight").value_or(0);
    const char* missing = nullptr;
    if (!(width > 0 && height > 0))
        missing = "MapWidth/MapHeight";
    else if (m_layer.empty() || !Read(movie, layer + "._visible"))
        missing = Build(movie, parent, layer, *view);
    if (missing)
    {
        Erase(movie, layer);
        // A broken local layer should leave a working world map available and vice versa.
        if (!m_failedLayers.fetch_or(bit))
        {
            ++m_mapFailures;
            spdlog::warn("Party markers unavailable until MapMenu reopens (check map.swf, {}.{})", root, missing);
        }
        return;
    }

    auto* camera = local                          ? aMenu.localMapCamera
                   : aMenu.worldCamera.cameraNode ? aMenu.worldCamera.GetNiCamera()
                                                  : nullptr;
    std::size_t index{};
    for (const auto& [id, marker] : view->members)
    {
        auto& clip = m_clips[index++];
        auto next = Locate(clip, marker, aMenu, camera);
        if (next)
            next = {next->first * width, next->second * height};
        if (clip.screen == next)
            continue;
        if (next)
        {
            Set(movie, clip.x, Number(next->first));
            Set(movie, clip.y, Number(next->second));
        }
        if (clip.screen.has_value() != next.has_value())
            Set(movie, clip.visible, Boolean(next.has_value()));
        clip.screen = next;
    }
}
} // namespace Coop::Native
