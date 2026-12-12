#pragma once

#include <cstdint>
#include <nlohmann/json.hpp>

namespace Coop
{
struct CopyView;
}

namespace Diagnostics
{
// Frame thread only. The result owns its data and can outlive the game.
[[nodiscard]] nlohmann::json ActorSnapshot(uint32_t aForm, const Coop::CopyView* apView);
[[nodiscard]] nlohmann::json WorldSnapshot(const Coop::CopyView* apView);
} // namespace Diagnostics
