#pragma once

#include <TestHarness/Play/BodyFixture.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

struct Actor;
struct TESObjectREFR;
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
Json Jitter(const Json& aRequest);
void PollJitter(const Coop::Motion* apMotion);
void StopJitter();
Json Terrain(std::string_view aCommand, const Json& aRequest);
void PollTerrain();
void StopTerrain();
} // namespace TestHarness::Bodies
