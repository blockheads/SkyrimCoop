#pragma once
#include <Values/Identity.h>
#include <array>

namespace Coop
{
enum class WorldOp : uint8_t
{
    Place,
    Enable,
    Disable
};

struct WorldCommand
{
    ActorLife player{};
    WorldOp op{};
    uint32_t form{};
    uint8_t count{1};
    template <class T> void Fields(T& a) noexcept
    {
        a(player, op, form, count);
    }
    bool operator==(const WorldCommand&) const = default;
};

struct NpcMove
{
    ActorLife player{}, actor{};
    uint32_t marker{};
    std::array<float, 3> offset{};
    bool rotate{};
    template <class T> void Fields(T& a) noexcept
    {
        a(player, actor, marker, offset, rotate);
    }
    bool operator==(const NpcMove&) const = default;
};
} // namespace Coop
