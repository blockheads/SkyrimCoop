#pragma once
#include <Values/WorldObject.h>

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
struct WorldVisual
{
    VisualTarget target, facing;
    uint32_t form{};
    float seconds{};
    bool stop{}, flash{}, snapshot{}, camera{}, rotate{};
    template <class T> void Fields(T& a) noexcept
    {
        a(target, facing, form, seconds, stop, flash, snapshot, camera, rotate);
    }
    bool operator==(const WorldVisual&) const = default;
};
} // namespace Coop
