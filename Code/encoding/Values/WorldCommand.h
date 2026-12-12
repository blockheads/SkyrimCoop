#pragma once
#include <Values/Identity.h>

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
} // namespace Coop
