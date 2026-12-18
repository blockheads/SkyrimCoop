#pragma once
#include <Values/WorldObject.h>
#include <Wire/Archive.h>

namespace Coop
{
struct VisualTarget
{
    ActorLife body{};
    ObjectId object{};
    bool viewer{}; // A world script's player argument is this screen's own player.
    template <class T> void Fields(T& a) noexcept
    {
        a(body, object, viewer);
    }
    bool operator==(const VisualTarget&) const = default;
};

// The two parts of a VisualEffect are independent reference effects. Stop matches target and art or shader.
// A stop with no target, facing or form clears every temp effect (Game.ClearTempEffects).
inline constexpr uint32_t kSubgraphLength = 256;
struct WorldVisual
{
    VisualTarget target, facing;
    uint32_t form{};
    float seconds{};
    bool stop{}, flash{}, snapshot{}, camera{}, rotate{};
    std::string subgraph;
    template <class T> void Fields(T& a) noexcept
    {
        a(target, facing, form, seconds, stop, flash, snapshot, camera, rotate, Wire::Blob(subgraph, kSubgraphLength));
    }
    bool operator==(const WorldVisual&) const = default;
};
} // namespace Coop
