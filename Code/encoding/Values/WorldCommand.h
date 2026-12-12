#pragma once
#include <Values/Identity.h>
#include <array>

namespace Coop
{
inline constexpr uint32_t kScriptMarker = 0x3b;

enum class WorldOp : uint8_t
{
    Place,
    Enable,
    Disable,
    PlaceMarker,
    HideMarker
};

struct WorldCommand
{
    ActorLife player{};
    WorldOp op{};
    uint32_t form{};
    uint8_t count{1};
    uint32_t ticket{};
    template <class T> void Fields(T& a) noexcept
    {
        a(player, op, form, count);
        if (op == WorldOp::PlaceMarker || op == WorldOp::HideMarker)
            a(ticket);
    }
    bool operator==(const WorldCommand&) const = default;
};

struct NpcMove
{
    ActorLife player{}, actor{};
    uint32_t marker{};
    std::array<float, 3> offset{};
    bool rotate{};
    ActorLife target{}; // Exactly one of a placed marker or an actor life.
    template <class T> void Fields(T& a) noexcept
    {
        a(player, actor, marker, offset, rotate, target);
    }
    bool operator==(const NpcMove&) const = default;
};
} // namespace Coop
