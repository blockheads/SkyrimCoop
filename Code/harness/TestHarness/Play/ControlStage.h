#pragma once

#include <TestHarness/Play/PlayerInput.h>
#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace TestHarness::Controls
{
using Json = nlohmann::json;

inline Json Failure(std::string_view aReason)
{
    return {{"ok", false}, {"error", aReason}};
}

inline std::optional<Position> PointIn(const Json& aPoint)
{
    if (!aPoint.is_array() || aPoint.size() != 3 || !std::ranges::all_of(aPoint, [](const Json& aValue) {
            return aValue.is_number() && std::isfinite(aValue.get<float>());
        }))
        return {};
    return aPoint.get<Position>();
}

void WatchSwings(bool aActive);
[[nodiscard]] Json LastSwing();
[[nodiscard]] Json SwingCast(const Json& aRequest);
[[nodiscard]] std::optional<Json> StageView(std::string_view aCommand, const Json& aRequest);
[[nodiscard]] std::optional<Json> StageActor(std::string_view aCommand, const Json& aRequest);
} // namespace TestHarness::Controls
