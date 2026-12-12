#pragma once

#include <TestHarness/Play/WorldFixture.h>
#include <array>
#include <cstdint>
#include <map>
#include <set>

struct NiPoint3;
struct ProcessLists;
struct TESObjectREFR;

namespace TestHarness::Scenery
{
using Json = nlohmann::json;
using Visuals = std::map<uint32_t, std::set<uint32_t>>;

inline Json Error(const char* aMessage)
{
    return {{"ok", false}, {"error", aMessage}};
}

inline std::optional<uint32_t> Number(const Json& aValue)
{
    if (!aValue.is_number_integer() || aValue.get<uint64_t>() > UINT32_MAX)
        return {};
    return aValue.get<uint32_t>();
}

std::array<float, 3> Point(const NiPoint3& aPoint);
uint32_t Changes(const TESObjectREFR& aRef);
Visuals Playing(ProcessLists& aLists);
Json ReferenceEffects(const TESObjectREFR& aRef);
Json WorldState(const Json& aRequest);
Json FormBuffer(const Json& aRequest, bool aLoad);
} // namespace TestHarness::Scenery
