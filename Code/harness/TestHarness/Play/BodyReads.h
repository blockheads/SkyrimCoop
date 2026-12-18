#pragma once

#include <TestHarness/Play/BodyFixture.h>
#include <physics/BodyTypes.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

struct Actor;
struct bhkCharacterController;

namespace TestHarness::Bodies
{
using Json = nlohmann::json;
using Point = std::array<float, 3>;

inline Json Error(const char* aMessage)
{
    return {{"ok", false}, {"error", aMessage}};
}

inline uint32_t Number(const Json& aValue)
{
    if (!aValue.is_number_integer())
        return 0;
    const auto value = aValue.get<uint64_t>();
    return value <= std::numeric_limits<uint32_t>::max() ? static_cast<uint32_t>(value) : 0;
}

inline std::optional<Point> ReadPoint(const Json& aValue)
{
    if (!aValue.is_array() || aValue.size() != 3)
        return {};
    Point point{};
    for (size_t i = 0; i < point.size(); ++i)
    {
        if (!aValue[i].is_number())
            return {};
        point[i] = aValue[i].get<float>();
        if (!std::isfinite(point[i]))
            return {};
    }
    return point;
}

TESObjectREFR* Reference(uint32_t aForm);
bhkCharacterController* Controller(const Actor& aActor);
Json Inspect(std::string_view aCommand, Actor& aActor);
Json Trace(const Json& aRequest);
void PollTrace(const Coop::Motion* apMotion);
void StopTrace();
// A body write the adapter carried out (g_bodyWriteObserver): counted for a traced reference's next row.
void ObserveWrite(uint32_t aForm, Coop::BodyWrite aWrite);
// A body write reached this reference in the running game: the end comparison's 'moved'.
[[nodiscard]] bool Written(uint32_t aForm);
Json Jitter(const Json& aRequest);
void PollJitter(const Coop::Motion* apMotion);
void StopJitter();

struct Grid
{
    Point at;
    float cell, west, north;
    int side;

    [[nodiscard]] float X(int aColumn) const { return west + (static_cast<float>(aColumn) + 0.5f) * cell; }
    [[nodiscard]] float Y(int aRow) const { return north - (static_cast<float>(aRow) + 0.5f) * cell; }
};
void ReadNavmesh(Json& aResult, const Grid& aGrid, uint32_t aTarget);
Json Terrain(std::string_view aCommand, const Json& aRequest);
void PollTerrain();
void StopTerrain();
} // namespace TestHarness::Bodies
