#include <AI/Movement/Pathing.h>
#include <NoCopyMove.h>
#include <Functions/AI.h>
#include <Functions/Core.h>
#include <PlayerCharacter.h>
#include <TestHarness/Play/BodyParts.h>
#include <algorithm>
#include <vector>

namespace TestHarness::Bodies
{
namespace
{
struct AnyTriangle final : FindTriangleForLocationFilter
{
    bool IsValidTri(NiPoint3*, void*, uint16_t, NiPoint3*) override { return true; }
};

// Keep the pathing cell held until the last triangle read. See docs/re/systems/pathing.md.
struct Location
{
    NO_COPY_MOVE(Location);
    BSPathingLocation value{};
    uint32_t mesh{};

    Location(void* apPathing, PlayerCharacter& aPlayer, const NiPoint3& aPoint)
    {
        ENGINE_FUNCTION(create, 30640);
        ENGINE_FUNCTION(resolve, 90369);
        create(apPathing, &value, &aPoint, aPlayer.parentCell, aPlayer.GetWorldSpace());
        AnyTriangle filter;
        if (resolve(&value, &filter) && value.navMeshInfo && value.triangle != 0xFFFF)
            mesh = value.navMeshInfo->navMeshId;
    }
    ~Location()
    {
        ENGINE_FUNCTION(release, 90350);
        release(&value);
    }
    Location(const Location&) = delete;
    Location& operator=(const Location&) = delete;
};

struct Pieces
{
    std::vector<int> labels;
    std::vector<size_t> sizes;

    // Flood the player's triangle first, then the target's, then the others. One-way ledges never
    // relabel a region already reached from an earlier start.
    int Visit(const BSNavmesh& aMesh, uint32_t aId, uint32_t aStart)
    {
        const auto& triangles = aMesh.triangles;
        if (aStart >= triangles.size || (triangles.data[aStart].flags & BSNavmeshTriangle::kDeleted))
            return -1;
        if (labels[aStart] >= 0)
            return labels[aStart];
        const int label = static_cast<int>(sizes.size());
        std::vector<uint32_t> pending{aStart};
        labels[aStart] = label;
        for (size_t i = 0; i < pending.size(); ++i)
        {
            const auto& triangle = triangles.data[pending[i]];
            for (int edge = 0; edge < 3; ++edge)
            {
                auto next = triangle.triangles[edge];
                if (triangle.flags & (BSNavmeshTriangle::kEdge0Link << edge))
                {
                    if (!aMesh.extraEdgeInfo.data || next >= aMesh.extraEdgeInfo.size)
                        continue;
                    const auto& link = aMesh.extraEdgeInfo.data[next];
                    if (link.otherMeshId != aId)
                        continue;
                    next = link.triangle;
                }
                if (next >= triangles.size || labels[next] >= 0 || (triangles.data[next].flags & BSNavmeshTriangle::kDeleted))
                    continue;
                labels[next] = label;
                pending.push_back(next);
            }
        }
        sizes.push_back(pending.size());
        return label;
    }
};

// At each cell centre keep the covering triangle nearest the requested height.
Json Raster(const Grid& aGrid, const BSNavmesh& aMesh, const Pieces& aPieces)
{
    const size_t count = static_cast<size_t>(aGrid.side) * static_cast<size_t>(aGrid.side);
    std::vector<int> piece(count, -1);
    std::vector<float> z(count);
    const auto index = [&](float aDistance) {
        return static_cast<int>(std::clamp(aDistance / aGrid.cell, 0.f, static_cast<float>(aGrid.side - 1)));
    };
    for (uint32_t i = 0; i < aMesh.triangles.size; ++i)
    {
        const auto& vertices = aMesh.triangles.data[i].vertices;
        if (aPieces.labels[i] < 0 || std::max({vertices[0], vertices[1], vertices[2]}) >= aMesh.vertices.size)
            continue;
        const auto& a = aMesh.vertices.data[vertices[0]];
        const auto& b = aMesh.vertices.data[vertices[1]];
        const auto& c = aMesh.vertices.data[vertices[2]];
        const float det = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
        if (std::abs(det) < 0.001f)
            continue;
        const int left = index(std::min({a.x, b.x, c.x}) - aGrid.west);
        const int right = index(std::max({a.x, b.x, c.x}) - aGrid.west);
        const int top = index(aGrid.north - std::max({a.y, b.y, c.y}));
        const int bottom = index(aGrid.north - std::min({a.y, b.y, c.y}));
        for (int row = top; row <= bottom; ++row)
            for (int col = left; col <= right; ++col)
            {
                const float x = aGrid.X(col) - c.x, y = aGrid.Y(row) - c.y;
                const float u = ((b.y - c.y) * x + (c.x - b.x) * y) / det;
                const float v = ((c.y - a.y) * x + (a.x - c.x) * y) / det;
                if (u < 0 || v < 0 || u + v > 1)
                    continue;
                const auto cell = static_cast<size_t>(row) * static_cast<size_t>(aGrid.side) + static_cast<size_t>(col);
                const float height = a.z * u + b.z * v + c.z * (1.f - u - v);
                if (piece[cell] < 0 || std::abs(height - aGrid.at[2]) < std::abs(z[cell] - aGrid.at[2]))
                {
                    piece[cell] = aPieces.labels[i];
                    z[cell] = height;
                }
            }
    }
    auto heights = Json::array();
    for (size_t i = 0; i < count; ++i)
        heights.push_back(piece[i] < 0 ? Json(nullptr) : Json(std::lround(z[i])));
    return {{"z", std::move(heights)}, {"piece", piece}, {"sizes", aPieces.sizes}};
}

Json Describe(const TESObjectREFR& aRef)
{
    const char* name = aRef.baseForm ? aRef.baseForm->GetName() : nullptr;
    return {{"ref", aRef.formID}, {"name", name ? name : ""}, {"base", aRef.baseForm ? aRef.baseForm->formID : 0u},
            {"at", Coordinates(aRef.position)}};
}

Json Obstacles(uint32_t aMesh)
{
    POINTER_SKYRIMSE(NavMeshObstacleManager*, obstacles, 400442);
    const auto* manager = *obstacles.Get();
    auto result = Json::array();
    if (!manager || !manager->entries)
        return result;
    for (uint32_t i = 0; i < manager->capacity; ++i)
    {
        const auto& entry = manager->entries[i];
        const auto* ref = entry.next ? Reference(entry.refFormId) : nullptr;
        if (!ref)
            continue;
        bool onMesh = false;
        if (auto* obstacle = entry.obstacle)
        {
            // Same hold as the native obstacle listing (30514).
            _InterlockedIncrement(&obstacle->refCount);
            const auto& cuts = obstacle->cuts;
            for (uint32_t j = 0; cuts.data && j < cuts.size && !onMesh; ++j)
                if (const auto* cut = cuts.data[j])
                    for (uint32_t k = 0; cut->navMeshes.data && k < cut->navMeshes.size; ++k)
                        if (const auto* mesh = cut->navMeshes.data[k]; mesh && mesh->navMeshId == aMesh)
                            onMesh = true;
            if (!_InterlockedDecrement(&obstacle->refCount))
                obstacle->vtable[1](obstacle);
        }
        auto row = Describe(*ref);
        row["on_navmesh"] = onMesh;
        result.push_back(std::move(row));
    }
    return result;
}
} // namespace

void ReadNavmesh(Json& aResult, const Grid& aGrid, uint32_t aTarget)
{
    const auto* target = Reference(aTarget);
    aResult["toward"] = target ? Describe(*target) : Json(nullptr);
    POINTER_SKYRIMSE(void*, pathing, 401037);
    auto* system = *pathing.Get();
    auto& player = *PlayerCharacter::Get();
    if (!system)
        return;
    const auto [x, y, z] = aGrid.at;
    Location spot(system, player, NiPoint3(glm::vec3(x, y, z)));
    const auto* mesh = spot.mesh ? spot.value.navMeshInfo->navMesh : nullptr;
    if (!mesh || !mesh->triangles.data || !mesh->vertices.data)
        return;
    Pieces pieces{std::vector<int>(mesh->triangles.size, -1)};
    const auto label = [&](const NiPoint3& aPoint) {
        const Location at(system, player, aPoint);
        return at.mesh == spot.mesh ? pieces.Visit(*mesh, spot.mesh, at.value.triangle) : -1;
    };
    const int mine = label(player.position), theirs = target ? label(target->position) : -1;
    for (uint32_t i = 0; i < mesh->triangles.size; ++i)
        pieces.Visit(*mesh, spot.mesh, i);
    auto nav = Raster(aGrid, *mesh, pieces);
    nav["id"] = spot.mesh;
    nav["player"] = mine;
    nav["target"] = theirs;
    aResult["navmesh"] = std::move(nav);
    aResult["obstacles"] = Obstacles(spot.mesh);
}
} // namespace TestHarness::Bodies
