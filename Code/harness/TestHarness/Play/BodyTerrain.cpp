#include <Forms/TESObjectCELL.h>
#include <Havok/bhkCollision.h>
#include <Havok/Raycast.h>
#include <Havok/bhkCharacterController.h>
#include <PlayerCharacter.h>
#include <TestHarness/Play/BodyParts.h>
#include <algorithm>
#include <set>

namespace TestHarness::Bodies
{
namespace
{
constexpr auto kUnavailable = "no physics world or this frame's picks are spent";

Json Ray(const GameRaycast::RayHit& aHit)
{
    if (!aHit.Hit)
        return {{"hit", false}, {"distance", aHit.Distance}};
    return {{"hit", true},           {"distance", aHit.Distance}, {"point", aHit.Point}, {"normal", aHit.Normal},
            {"ref", aHit.Reference}, {"layer", aHit.Layer},       {"simulated", aHit.Simulated}};
}

Json Surroundings(Point aSpot, float aRadius)
{
    const auto [x, y, z] = aSpot;
    const auto cast = [](Point aFrom, Point aTo) { return GameRaycast::CastRay(aFrom.data(), aTo.data()); };
    const auto floor = cast({x, y, z + 60}, {x, y, z - 1000});
    const auto ceiling = cast({x, y, z + 60}, {x, y, z + 2000});
    if (!floor || !ceiling)
        return Error(kUnavailable);
    Json result{{"ok", true}, {"at", aSpot}, {"floor", Ray(*floor)}, {"ceiling", Ray(*ceiling)}};
    for (const auto height : {30.f, 100.f})
    {
        auto ring = Json::array();
        for (int i = 0; i < 16; ++i)
        {
            const float bearing = static_cast<float>(i) * 22.5f;
            const float angle = glm::radians(bearing);
            const auto hit = cast({x, y, z + height}, {x + aRadius * std::sin(angle), y + aRadius * std::cos(angle), z + height});
            if (!hit)
                return Error(kUnavailable);
            auto ray = Ray(*hit);
            ray["bearing"] = bearing;
            ring.push_back(std::move(ray));
        }
        result["rings"][height == 30.f ? "knee" : "chest"] = std::move(ring);
    }
    return result;
}

Json Capsule(const Actor& aPlayer)
{
    const auto* capsule = Controller(aPlayer);
    if (!capsule)
        return {{"found", false}};
    constexpr float scale = cHavokToGame;
    // The player's proxy slope reads zero on 1.7.104. terrain.py supplies its documented estimate.
    return {{"found", true}, {"radius", capsule->radius * scale}, {"height", capsule->height * scale},
            {"actor_height", capsule->actorHeight * scale}, {"scale", capsule->scale}};
}

bool ActorHit(const GameRaycast::RayHit& aHit)
{
    const auto* form = aHit.Reference ? TESForm::GetById(aHit.Reference) : nullptr;
    return form && form->formType == Actor::Type;
}

// A failed pick is distinct from open air. Retry this whole column on a fresh frame.
std::optional<Json> Column(float aX, float aY, float aTop, float aBottom)
{
    const auto vertical = [&](float aFrom, float aTo) {
        const Point from{aX, aY, aFrom}, to{aX, aY, aTo};
        return GameRaycast::CastRay(from.data(), to.data());
    };
    auto surfaces = Json::array();
    unsigned picks = 0;
    for (float from = aTop; from > aBottom && surfaces.size() < 4;)
    {
        if (++picks > 64)
            return {};
        const auto hit = vertical(from, aBottom);
        if (!hit)
            return {};
        if (!hit->Hit)
            break;
        const float z = hit->Point[2];
        from = z - 4.f;
        if (ActorHit(*hit))
            continue;
        long room = -1;
        if (hit->Normal[2] > 0.5f)
            for (float above = z + 5; above < z + 205;)
            {
                if (++picks > 64)
                    return {};
                const auto ceiling = vertical(above, z + 205);
                if (!ceiling)
                    return {};
                if (!ceiling->Hit)
                    break;
                if (!ActorHit(*ceiling))
                {
                    room = std::lround(ceiling->Point[2] - z);
                    break;
                }
                above = ceiling->Point[2] + 4.f;
            }
        surfaces.push_back({std::lround(z), std::round(hit->Normal[2] * 100.f) / 100.f, hit->Reference, hit->Layer, room,
                            hit->Simulated});
    }
    return surfaces;
}

struct Scan
{
    Grid grid;
    uint32_t ticket{}, cell{}, toward{};
    float top{}, bottom{};
    uint32_t frames{}, misses{};
    int next{};
    Json columns = Json::array();
    std::set<uint32_t> refs;
    Json result;

    [[nodiscard]] int Count() const { return grid.side * grid.side; }

    void Fail(const char* aReason)
    {
        columns.clear();
        refs.clear();
        result = Error(aReason);
        result["done"] = true;
    }

    void Finish(const PlayerCharacter& aPlayer)
    {
        auto labels = Json::object();
        for (const auto id : refs)
            if (const auto* ref = Reference(id); ref && ref->baseForm)
            {
                const auto* name = ref->baseForm->GetName();
                labels[std::to_string(id)] = {{"base", ref->baseForm->formID}, {"name", name ? name : ""}};
            }
        result = {{"ok", true}, {"done", true}, {"at", grid.at}, {"frames", frames}, {"cell", grid.cell},
                  {"cols", grid.side}, {"rows", grid.side}, {"west", grid.west}, {"north", grid.north},
                  {"player", Coordinates(aPlayer.position)}, {"capsule", Capsule(aPlayer)}};
        result["columns"] = std::move(columns);
        result["references"] = std::move(labels);
        ReadNavmesh(result, grid, toward);
    }
};
std::optional<Scan> s_scan;
uint32_t s_ticket{};
} // namespace

void PollTerrain()
{
    if (!s_scan || !s_scan->result.is_null())
        return;
    auto& scan = *s_scan;
    auto* player = PlayerCharacter::Get();
    if (!player || !player->parentCell || player->parentCell->formID != scan.cell)
    {
        scan.Fail("terrain scan left its starting cell");
        return;
    }
    ++scan.frames;
    for (int count = 0; count < 400 && scan.next < scan.Count(); ++count)
    {
        const auto& grid = scan.grid;
        auto column = Column(grid.X(scan.next % grid.side), grid.Y(scan.next / grid.side), scan.top, scan.bottom);
        if (!column)
        {
            if (!count && ++scan.misses >= 3)
                scan.Fail("terrain pick unavailable across three fresh frames");
            return;
        }
        scan.misses = 0;
        for (const auto& hit : *column)
            if (const auto ref = Number(hit[2]))
                scan.refs.insert(ref);
        scan.columns.push_back(std::move(*column));
        ++scan.next;
    }
    if (scan.next == scan.Count())
        scan.Finish(*player);
}

Json Terrain(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand == "terrain_result")
    {
        if (!s_scan || Number(aRequest.at("ticket")) != s_scan->ticket)
            return Error("no such terrain scan");
        if (!s_scan->result.is_null())
            return s_scan->result;
        return {{"ok", true}, {"done", false}, {"frames", s_scan->frames}, {"progress", s_scan->next}, {"of", s_scan->Count()}};
    }
    if (aCommand == "ray")
    {
        const auto from = ReadPoint(aRequest.at("from")), to = ReadPoint(aRequest.at("to"));
        const auto layer = aRequest.value("layer", int64_t{30});
        if (!from || !to || *from == *to || layer < 0 || layer > 127 ||
            (aRequest.contains("layer") && !aRequest["layer"].is_number_integer()))
            return Error("invalid ray endpoints or layer");
        const auto hit = GameRaycast::CastRay(from->data(), to->data(), static_cast<uint32_t>(layer));
        if (!hit)
            return Error(kUnavailable);
        return {{"ok", true}, {"ray", Ray(*hit)}};
    }

    auto* player = PlayerCharacter::Get();
    if (!player || !player->parentCell || !player->parentCell->GetbhkWorld())
        return Error(kUnavailable);
    const bool ring = aCommand == "surroundings";
    const auto* key = ring ? "spot" : "at";
    const auto at = aRequest.contains(key) ? ReadPoint(aRequest[key]) : std::optional{Coordinates(player->position)};
    const float radius = aRequest.value("radius", ring ? 500.f : 1000.f);
    if (!at || !std::isfinite(radius) || radius <= 0)
        return Error("invalid spot or radius");
    if (ring)
        return Surroundings(*at, radius);
    const float cell = std::clamp(aRequest.value("cell", 50.f), 10.f, 500.f);
    const float top = (*at)[2] + aRequest.value("up", 600.f), bottom = (*at)[2] - aRequest.value("down", 1500.f);
    if (!std::isfinite(top) || !std::isfinite(bottom) || top <= bottom)
        return Error("invalid scan height");
    const int side = 2 * static_cast<int>(std::ceil(std::clamp(radius, 100.f, 4000.f) / cell)) + 1;
    // The whole grid has to fit in one JSON reply, including up to four hits per cell.
    if (side > 257)
        return Error("terrain grid exceeds 257 cells per side, increase cell size");
    const float half = static_cast<float>(side) * cell / 2;
    const auto target = aRequest.contains("toward") ? Number(aRequest["toward"]) : 0u;
    if (aRequest.contains("toward") && !target)
        return Error("invalid target reference");
    if (++s_ticket == 0)
        ++s_ticket;
    s_scan.emplace(Scan{{*at, cell, (*at)[0] - half, (*at)[1] + half, side}, s_ticket, player->parentCell->formID, target, top, bottom});
    return {{"ok", true}, {"ticket", s_ticket}};
}

void StopTerrain()
{
    s_scan.reset();
}
} // namespace TestHarness::Bodies
