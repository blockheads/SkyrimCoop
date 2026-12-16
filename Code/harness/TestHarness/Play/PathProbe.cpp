#include <AI/Movement/Pathing.h>
#include <Actor.h>
#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Memory.h>
#include <RTTI.h>
#include <TestHarness/Play/ActorProbes.h>
#include <adapters/Actors/Reference.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <intrin.h>
#include <limits>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;
struct PathEnd
{
    bool resolved = false;
    uint32_t navMesh = 0;
    uint16_t triangle = 0xFFFF;
    std::array<float, 3> at{};
    std::array<float, 3> point{};
    uint16_t triangleFlags = 0; // 0x1000: under a closed door (BSNavmesh::AddClosedDoor 91167)
    uint32_t closedDoor = 0;    // that door's reference, when the triangle is in the navmesh's closed doors
};
struct PathProbe
{
    bool built = false; // the engine's search found a path
    bool incomplete = false;
    uint32_t virtualNodes = 0;
    uint32_t nodes = 0;
    float pathLength = 0.f;                 // the search's path through its nodes, then on to the goal, units
    std::vector<std::array<float, 3>> path; // the search's loaded nodes, in order
    PathEnd start;
    PathEnd goal;
    // Both ends on one navmesh: whether its triangles join them (edges only, no other navmesh), the fewest
    // triangles between, the closed-door triangles on that way and the navmesh's obstacles.
    bool sameNavmesh = false;
    bool linked = false;
    uint32_t hops = 0;
    float wayLength = 0.f;                 // along the joined way's triangle centres, units
    std::vector<std::array<float, 3>> way; // the joined way: edge midpoints and triangle centres, from the start
    uint32_t closedDoorsOnWay = 0;
    uint32_t ledgesOnWay = 0;    // jump links (up or down) the way crosses
    uint32_t portalsOnWay = 0;   // same-navmesh portals and switchable portals it crosses
    uint32_t goalPiece = 0;      // triangles the goal's triangle reaches by every link in its own navmesh
    uint32_t goalPieceExits = 0; // links from that piece into other navmeshes
    // Doors on each piece's triangles (form ids; 0 a door without a reference), and which the search holds closed.
    std::vector<uint32_t> startDoors;
    std::vector<uint32_t> goalDoors;
    std::vector<uint32_t> closedDoors;
    uint32_t obstacles = 0;
    // Every reference the obstacle manager has cutting navmeshes, and whether it cuts the start's navmesh.
    struct Obstacle
    {
        uint32_t ref = 0;
        uint32_t base = 0;
        std::string name; // the base form's name
        uint8_t kind = 0; // the base form's type
        bool actor = false;
        bool onNavmesh = false;
        float distance = 0.f; // from the actor pathing
    };
    std::vector<Obstacle> obstacleRefs;
    // Unjoined ends: the nearest walkable step from the start's piece onto the goal's (triangle centres no steeper
    // than a ramp, ~22 degrees), and the way to it along the start's piece (shared edges' midpoints), for crossing by
    // input.
    bool crossable = false;
    std::vector<std::array<float, 3>> crossingRoute; // ends at the start side's centre
    std::array<float, 3> crossingTo{};               // the goal side's centre
    float crossingGap = 0.f;
};

// Any triangle counts: the closest one, as the path builder's own lookup starts from.
struct AnyTriangle final : FindTriangleForLocationFilter
{
    bool IsValidTri(NiPoint3*, void*, uint16_t, NiPoint3*) override
    {
        return true;
    }
};

PathEnd ResolvePathEnd(BSPathingLocation& aLocation)
{
    ENGINE_FUNCTION(s_resolve, 90369); // BSPathingLocation::ResolveToClosestNavmeshAndTriangle
    PathEnd end;
    end.at = {aLocation.location.x, aLocation.location.y, aLocation.location.z};
    AnyTriangle filter;
    end.resolved = s_resolve.Get()(&aLocation, &filter) && aLocation.navMeshInfo && aLocation.triangle != 0xFFFF;
    if (end.resolved)
    {
        end.navMesh = aLocation.navMeshInfo->navMeshId;
        end.triangle = aLocation.triangle;
        end.point = {aLocation.location.x, aLocation.location.y, aLocation.location.z};
        if (const BSNavmesh* pNavmesh = aLocation.navMeshInfo->navMesh;
            pNavmesh && pNavmesh->triangles.data && end.triangle < pNavmesh->triangles.size)
        {
            end.triangleFlags = pNavmesh->triangles.data[end.triangle].flags;
            for (uint32_t i = 0; i < pNavmesh->closedDoors.size; ++i)
            {
                const BSNavmeshClosedDoor& cDoor = pNavmesh->closedDoors.data[i];
                if (cDoor.triangleIndex != end.triangle)
                    continue;
                end.closedDoor = cDoor.door ? TESObjectREFR::FormIdByHandle(cDoor.door->refHandle) : 0;
                if (!end.closedDoor)
                    end.closedDoor = 0xFFFFFFFF;
            }
        }
    }
    return end;
}

// Breadth first over one navmesh's triangles: edges, and linked edges whose portal or ledge stays in this navmesh
// (BSNavmeshTriangle::triangles; a linked edge's value indexes extraEdgeInfo). Kind per step: 0 edge, else 1 + type.
struct NavmeshStep
{
    uint16_t from = 0xFFFF;
    uint8_t kind = 0;
};

uint32_t WalkFrom(const BSNavmesh& acNavmesh, uint32_t aMeshId, uint16_t aFrom, std::vector<NavmeshStep>& aSteps,
                  uint32_t& aExits)
{
    const uint32_t cCount = std::min<uint32_t>(acNavmesh.triangles.size, 0xFFFF);
    aSteps.assign(cCount, {});
    std::vector<uint16_t> queue{aFrom};
    aSteps[aFrom].from = aFrom;
    for (size_t i = 0; i < queue.size(); ++i)
    {
        const BSNavmeshTriangle& cTriangle = acNavmesh.triangles.data[queue[i]];
        for (int edge = 0; edge < 3; ++edge)
        {
            uint16_t next = cTriangle.triangles[edge];
            uint8_t kind = 0;
            if (cTriangle.flags & (BSNavmeshTriangle::kEdge0Link << edge))
            {
                if (!acNavmesh.extraEdgeInfo.data || next >= acNavmesh.extraEdgeInfo.size)
                    continue;
                const BSNavmeshEdgeExtraInfo& cLink = acNavmesh.extraEdgeInfo.data[next];
                if (cLink.otherMeshId != aMeshId)
                {
                    ++aExits;
                    continue;
                }
                next = cLink.triangle;
                kind = static_cast<uint8_t>(1 + cLink.type);
            }
            if (next == 0xFFFF || next >= cCount || aSteps[next].from != 0xFFFF ||
                (acNavmesh.triangles.data[next].flags & BSNavmeshTriangle::kDeleted))
                continue;
            aSteps[next] = {queue[i], kind};
            queue.push_back(next);
        }
    }
    return static_cast<uint32_t>(queue.size());
}

std::array<float, 3> TriangleCentre(const BSNavmesh& acNavmesh, uint16_t aTriangle)
{
    std::array<float, 3> centre{};
    for (const uint16_t cVertex : acNavmesh.triangles.data[aTriangle].vertices)
    {
        if (cVertex >= acNavmesh.vertices.size)
            continue;
        const NiPoint3& cAt = acNavmesh.vertices.data[cVertex];
        centre[0] += cAt.x / 3.f;
        centre[1] += cAt.y / 3.f;
        centre[2] += cAt.z / 3.f;
    }
    return centre;
}

// The edge two triangles share (its midpoint), or the later one's centre when a link joins them instead.
std::array<float, 3> SharedEdgeMidpoint(const BSNavmesh& acNavmesh, uint16_t aA, uint16_t aB)
{
    std::array<float, 3> mid{};
    int shared = 0;
    for (const uint16_t cVertex : acNavmesh.triangles.data[aA].vertices)
    {
        const auto& cOther = acNavmesh.triangles.data[aB].vertices;
        if (cVertex >= acNavmesh.vertices.size ||
            std::find(std::begin(cOther), std::end(cOther), cVertex) == std::end(cOther))
            continue;
        const NiPoint3& cAt = acNavmesh.vertices.data[cVertex];
        mid[0] += cAt.x / 2.f;
        mid[1] += cAt.y / 2.f;
        mid[2] += cAt.z / 2.f;
        ++shared;
    }
    return shared == 2 ? mid : TriangleCentre(acNavmesh, aB);
}

// The nearest walkable step between two unjoined pieces, and the start piece's way to it.
void FindCrossing(const BSNavmesh& acNavmesh, uint16_t aFrom, const std::vector<NavmeshStep>& acSteps,
                  const std::vector<NavmeshStep>& acGoalSteps, PathProbe& aProbe)
{
    // Triangle indices are 16-bit (0xFFFF: none).
    const auto cCount = static_cast<uint16_t>(std::min<uint32_t>(acNavmesh.triangles.size, 0xFFFF));
    std::vector<uint16_t> startSide, goalSide;
    for (uint16_t i = 0; i < cCount; ++i)
    {
        if (acSteps[i].from != 0xFFFF)
            startSide.push_back(i);
        else if (acGoalSteps[i].from != 0xFFFF)
            goalSide.push_back(i);
    }
    // Goal-side centres sorted by x: each start only looks at those within the best gap so far in x (a sweep).
    std::vector<std::array<float, 3>> goalCentres;
    goalCentres.reserve(goalSide.size());
    for (const uint16_t cTriangle : goalSide)
        goalCentres.push_back(TriangleCentre(acNavmesh, cTriangle));
    std::sort(goalCentres.begin(), goalCentres.end(), [](const auto& acA, const auto& acB) { return acA[0] < acB[0]; });
    float best = std::numeric_limits<float>::max();
    uint16_t bestStart = 0xFFFF;
    for (const uint16_t cTriangle : startSide)
    {
        const auto cAt = TriangleCentre(acNavmesh, cTriangle);
        auto it = std::lower_bound(goalCentres.begin(), goalCentres.end(), cAt[0] - best,
                                   [](const auto& acCentre, float aX) { return acCentre[0] < aX; });
        for (; it != goalCentres.end() && (*it)[0] <= cAt[0] + best; ++it)
        {
            const float cFlat = std::hypot((*it)[0] - cAt[0], (*it)[1] - cAt[1]);
            const float cRise = std::abs((*it)[2] - cAt[2]);
            const float cGap = std::hypot(cFlat, cRise);
            if (cRise > 0.4f * cFlat + 20.f || cGap >= best) // steeper than a ramp (~22 degrees): a wall or a drop
                continue;
            best = cGap;
            bestStart = cTriangle;
            aProbe.crossingTo = *it;
        }
    }
    if (bestStart == 0xFFFF)
        return;
    aProbe.crossable = true;
    aProbe.crossingGap = best;
    std::vector<std::array<float, 3>> route{TriangleCentre(acNavmesh, bestStart)};
    for (uint16_t at = bestStart; at != aFrom; at = acSteps[at].from)
        route.push_back(SharedEdgeMidpoint(acNavmesh, acSteps[at].from, at));
    aProbe.crossingRoute.assign(route.rbegin(), route.rend());
}

void WalkNavmesh(const BSNavmesh& acNavmesh, uint32_t aMeshId, uint16_t aFrom, uint16_t aTo, PathProbe& aProbe)
{
    const uint32_t cCount = std::min<uint32_t>(acNavmesh.triangles.size, 0xFFFF);
    aProbe.obstacles = acNavmesh.obstacles.size;
    if (!acNavmesh.triangles.data || !acNavmesh.vertices.data || aFrom >= cCount || aTo >= cCount)
        return;
    std::vector<NavmeshStep> goalSteps, steps;
    uint32_t exits = 0;
    aProbe.goalPiece = WalkFrom(acNavmesh, aMeshId, aTo, goalSteps, aProbe.goalPieceExits);
    WalkFrom(acNavmesh, aMeshId, aFrom, steps, exits);
    const auto doorId = [](const PathingDoor* apDoor) {
        return apDoor ? TESObjectREFR::FormIdByHandle(apDoor->refHandle) : 0u;
    };
    for (uint32_t i = 0; i < acNavmesh.doorPortals.size; ++i)
    {
        const BSNavmeshDoorPortal& cPortal = acNavmesh.doorPortals.data[i];
        if (cPortal.owningTriangleIndex >= cCount)
            continue;
        if (steps[cPortal.owningTriangleIndex].from != 0xFFFF)
            aProbe.startDoors.push_back(doorId(cPortal.door));
        if (goalSteps[cPortal.owningTriangleIndex].from != 0xFFFF)
            aProbe.goalDoors.push_back(doorId(cPortal.door));
    }
    for (uint32_t i = 0; i < acNavmesh.closedDoors.size; ++i)
        aProbe.closedDoors.push_back(doorId(acNavmesh.closedDoors.data[i].door));
    if (steps[aTo].from == 0xFFFF)
        return FindCrossing(acNavmesh, aFrom, steps, goalSteps, aProbe);
    aProbe.linked = true;
    for (uint16_t at = aTo; at != aFrom; at = steps[at].from)
    {
        ++aProbe.hops;
        aProbe.way.push_back(TriangleCentre(acNavmesh, at));
        aProbe.way.push_back(SharedEdgeMidpoint(acNavmesh, at, steps[at].from));
        const auto cHere = TriangleCentre(acNavmesh, at), cBefore = TriangleCentre(acNavmesh, steps[at].from);
        aProbe.wayLength += std::hypot(cHere[0] - cBefore[0], cHere[1] - cBefore[1], cHere[2] - cBefore[2]);
        const uint8_t cKind = steps[at].kind;
        aProbe.ledgesOnWay +=
            cKind == 1 + BSNavmeshEdgeExtraInfo::kLedgeUp || cKind == 1 + BSNavmeshEdgeExtraInfo::kLedgeDown;
        aProbe.portalsOnWay +=
            cKind == 1 + BSNavmeshEdgeExtraInfo::kPortal || cKind == 1 + BSNavmeshEdgeExtraInfo::kEnableDisablePortal;
        for (uint32_t door = 0; door < acNavmesh.closedDoors.size; ++door)
            aProbe.closedDoorsOnWay += acNavmesh.closedDoors.data[door].triangleIndex == at;
    }
    std::reverse(aProbe.way.begin(), aProbe.way.end()); // from the start
}

// The obstacle manager's references (NavMeshObstacleManager::PrintObstacles 30514), each with the navmeshes it cuts.
void ReadObstacles(const Actor& acActor, uint32_t aMeshId, PathProbe& aProbe)
{
    POINTER_SKYRIMSE(NavMeshObstacleManager*, s_obstacles, 400442);
    const NavMeshObstacleManager* pManager = *s_obstacles.Get();
    if (!pManager || !pManager->entries)
        return;
    for (uint32_t i = 0; i < pManager->capacity; ++i)
    {
        const NavmeshObstacleEntry& cEntry = pManager->entries[i];
        if (!cEntry.next)
            continue;
        PathProbe::Obstacle obstacle{.ref = cEntry.refFormId};
        if (const auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(cEntry.refFormId)))
        {
            if (const TESForm* pBase = pRef->baseForm)
            {
                obstacle.base = pBase->formID;
                obstacle.kind = static_cast<uint8_t>(pBase->formType);
                const char* cpName = pBase->GetName();
                obstacle.name = cpName ? cpName : "";
            }
            obstacle.actor = Cast<Actor>(pRef) != nullptr;
            const float dx = pRef->position.x - acActor.position.x, dy = pRef->position.y - acActor.position.y,
                        dz = pRef->position.z - acActor.position.z;
            obstacle.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        // Held while read, as the game's PrintObstacles (30514) does; the game reads the map on its thread unlocked.
        NavmeshObstacle* pObstacle = cEntry.obstacle;
        if (pObstacle)
            _InterlockedIncrement(&pObstacle->refCount);
        for (uint32_t cut = 0; pObstacle && pObstacle->cuts.data && cut < pObstacle->cuts.size; ++cut)
        {
            const NavmeshObstacleCut* pCut = pObstacle->cuts.data[cut];
            for (uint32_t mesh = 0; pCut && pCut->navMeshes.data && mesh < pCut->navMeshes.size; ++mesh)
                obstacle.onNavmesh |= pCut->navMeshes.data[mesh] && pCut->navMeshes.data[mesh]->navMeshId == aMeshId;
        }
        if (pObstacle && _InterlockedDecrement(&pObstacle->refCount) == 0)
            pObstacle->vtable[1](pObstacle);
        aProbe.obstacleRefs.push_back(std::move(obstacle));
    }
}

Json Answer(const PathProbe& aProbe)
{
    const auto hex = [](const std::vector<uint32_t>& acIds) {
        Json ids = Json::array();
        for (const uint32_t cId : acIds)
            ids.push_back(std::format("{:X}", cId));
        return ids;
    };
    const auto end = [](const PathEnd& acEnd) {
        return Json{{"resolved", acEnd.resolved},
                    {"navmesh", std::format("{:X}", acEnd.navMesh)},
                    {"triangle", acEnd.triangle},
                    {"at", acEnd.at},
                    {"point", acEnd.point},
                    {"triangle_flags", acEnd.triangleFlags},
                    {"closed_door", std::format("{:X}", acEnd.closedDoor)}};
    };
    Json obstacleRefs = Json::array();
    for (const auto& cObstacle : aProbe.obstacleRefs)
        obstacleRefs.push_back({{"ref", std::format("{:X}", cObstacle.ref)},
                                {"base", std::format("{:X}", cObstacle.base)},
                                {"name", cObstacle.name},
                                {"kind", cObstacle.kind},
                                {"actor", cObstacle.actor},
                                {"on_navmesh", cObstacle.onNavmesh},
                                {"distance", cObstacle.distance}});
    Json crossing = nullptr;
    if (aProbe.crossable)
        crossing = {{"route", aProbe.crossingRoute}, {"to", aProbe.crossingTo}, {"gap", aProbe.crossingGap}};
    return {{"ok", true},
            {"obstacle_refs", std::move(obstacleRefs)},
            {"crossing", std::move(crossing)},
            {"built", aProbe.built},
            {"incomplete", aProbe.incomplete},
            {"virtual_nodes", aProbe.virtualNodes},
            {"nodes", aProbe.nodes},
            {"path_length", std::lround(aProbe.pathLength)},
            {"path", aProbe.path},
            {"start", end(aProbe.start)},
            {"goal", end(aProbe.goal)},
            {"same_navmesh", aProbe.sameNavmesh},
            {"linked", aProbe.linked},
            {"hops", aProbe.hops},
            {"way_length", std::lround(aProbe.wayLength)},
            {"way", aProbe.way},
            {"closed_doors_on_way", aProbe.closedDoorsOnWay},
            {"ledges_on_way", aProbe.ledgesOnWay},
            {"portals_on_way", aProbe.portalsOnWay},
            {"goal_piece", aProbe.goalPiece},
            {"goal_piece_exits", aProbe.goalPieceExits},
            {"obstacles", aProbe.obstacles},
            {"start_doors", hex(aProbe.startDoors)},
            {"goal_doors", hex(aProbe.goalDoors)},
            {"closed_doors", hex(aProbe.closedDoors)}};
}

// Keep native search storage local. Neither the request nor the solution goes to the movement controller.
struct Search
{
    PathingRequest* request{};
    BSPathingSolution* solution{};

    Search() = default;
    NO_COPY_MOVE(Search);
    ~Search()
    {
        if (solution)
        {
            ENGINE_FUNCTION(destroy, 90962);
            destroy(solution);
            Memory::Free(solution);
        }
        if (request && _InterlockedDecrement(reinterpret_cast<volatile long*>(&request->refCount)) == 0)
            request->vtable[0](request, 1);
    }
};

bool BuildPath(void* apBuilder, Actor& aActor, const TESObjectREFR& aTarget, PathProbe& aProbe)
{
    ENGINE_FUNCTION(construct, 30875);
    ENGINE_FUNCTION(fill, 37820);
    ENGINE_FUNCTION(empty, 90961);
    ENGINE_FUNCTION(build, 90396);
    Search search;
    auto* request = static_cast<PathingRequest*>(Memory::Allocate(sizeof(PathingRequest)));
    if (!request)
        return false;
    construct(request);
    search.request = request;
    search.request->refCount = 1;
    auto* solution = static_cast<BSPathingSolution*>(Memory::Allocate(sizeof(BSPathingSolution)));
    if (!solution)
        return false;
    empty(solution);
    search.solution = solution;
    search.solution->refCount = 1;
    fill(&aActor, &search.request, &aTarget.position, aTarget.parentCell, aTarget.GetWorldSpace(), -1.f, nullptr);
    if (!search.request)
        return false;
    aProbe.built = build(apBuilder, &search.request, &search.solution);
    if (!search.solution)
        return false;
    aProbe.incomplete = search.solution->incompletePath;
    aProbe.virtualNodes = search.solution->virtualNodeCount;
    aProbe.nodes = search.solution->pathingNodeCount;
    if (aProbe.built && search.solution->pathingNodes && aProbe.nodes)
    {
        NiPoint3 before = aActor.position;
        for (uint32_t i = 0; i <= aProbe.nodes; ++i)
        {
            const auto& here = i < aProbe.nodes ? search.solution->pathingNodes[i].location.location : aTarget.position;
            if (i < aProbe.nodes)
                aProbe.path.push_back({here.x, here.y, here.z});
            aProbe.pathLength += std::hypot(here.x - before.x, here.y - before.y, here.z - before.z);
            before = here;
        }
    }
    return true;
}
} // namespace

Json ProbePath(uint32_t aFrom, uint32_t aTarget)
{
    auto* actor = Cast<Actor>(TESForm::GetById(aFrom));
    const auto* target = Cast<TESObjectREFR>(TESForm::GetById(aTarget));
    if (!actor || actor->IsDeleted() || !actor->parentCell || !target || target->IsDeleted() || !target->parentCell)
        return {{"ok", false}, {"error", "path requires an actor and a reference in cells"}};
    const Coop::Native::Reference pin(actor->GetHandle().handle.iBits, actor, aFrom);
    POINTER_SKYRIMSE(void*, pathing, 401037);
    POINTER_SKYRIMSE(void*, builder, 401950);
    if (!pin.Get() || !*pathing.Get() || !*builder.Get())
        return {{"ok", false}, {"error", "path search unavailable"}};

    // PathToReference up to the search, without 37801 SetMovementPath (docs/re/systems/pathing.md).
    ENGINE_FUNCTION(actorLocation, 30635);
    ENGINE_FUNCTION(pointLocation, 30640);
    ENGINE_FUNCTION(release, 90350);
    BSPathingLocation start{}, goal{};
    actorLocation(*pathing.Get(), &start, actor);
    pointLocation(*pathing.Get(), &goal, &target->position, target->parentCell, target->GetWorldSpace());
    PathProbe probe;
    probe.start = ResolvePathEnd(start);
    probe.goal = ResolvePathEnd(goal);
    probe.sameNavmesh = probe.start.resolved && probe.goal.resolved && start.navMeshInfo == goal.navMeshInfo;
    if (probe.sameNavmesh && start.navMeshInfo->navMesh)
        WalkNavmesh(*start.navMeshInfo->navMesh, probe.start.navMesh, probe.start.triangle, probe.goal.triangle, probe);
    release(&start);
    release(&goal);
    ReadObstacles(*actor, probe.start.navMesh, probe);
    if (!BuildPath(*builder.Get(), *actor, *target, probe))
        return {{"ok", false}, {"error", "path search storage unavailable"}};
    return Answer(probe);
}
} // namespace TestHarness
