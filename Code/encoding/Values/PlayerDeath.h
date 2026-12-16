#pragma once
#include <Values/Identity.h>

namespace Coop
{
struct PlayerFall
{
    ActorLife body;
    ActorLife killer;
    template <class T> void Fields(T& a) noexcept
    {
        a(body, killer);
    }
    bool operator==(const PlayerFall&) const = default;
};

// Addressed to one player. A spectator joining a wipe has a seat but no installed character.
enum class RecoveryStage : uint8_t
{
    Fighting,
    Counting,
    Returning,
    Wiped,
    Waiting
};

struct Recovery
{
    ActorLife body;
    RecoveryStage stage{};
    uint32_t seconds{};
    template <class T> void Fields(T& a) noexcept
    {
        a(body, stage, seconds);
    }
    bool operator==(const Recovery&) const = default;
};
} // namespace Coop
