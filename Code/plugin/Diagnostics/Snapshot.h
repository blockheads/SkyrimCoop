#pragma once

#include <cstdint>
#include <nlohmann/json.hpp>

namespace Coop
{
struct CopyView;
struct ScriptStatus;
}

namespace Diagnostics
{
// The harness can also ask the package and scene queries a dialogue condition would see.
// Reports stick to raw state without going through these two intercepts.
enum class ActorRead
{
    Raw,
    Gameplay
};

// Frame thread only. The result owns its data and can outlive the game.
[[nodiscard]] nlohmann::json ScriptSnapshot(const Coop::ScriptStatus& aStatus);
[[nodiscard]] nlohmann::json ActorSnapshot(uint32_t aForm, const Coop::CopyView* apView);
[[nodiscard]] nlohmann::json WorldSnapshot(const Coop::CopyView* apView, ActorRead aRead = ActorRead::Raw);
} // namespace Diagnostics
