#pragma once
#include <Values/PlayerDeath.h>
#include <core/ActorTypes.h>
#include <optional>
#include <travel/TravelTypes.h>

namespace Coop
{
struct Survivor
{
    PlayerId player{};
    std::optional<Destination> place;
};

struct PartyLife
{
    PlayerId player{};
    ActorLife body{};
    bool alive{};
    bool fighting{};
    std::optional<Destination> place;
    std::optional<ReturnTrip> returning;
};

enum class RecoveryStep : uint8_t
{
    Wait,
    Travel,
    Cancel,
    Stand
};

struct RecoveryClock
{
    uint32_t remaining{10000};
    std::optional<uint64_t> previous;
};

// This player's fall, from its report until the ragdoll is gone.
enum class FallStage : uint8_t
{
    None,
    Down,
    Landed,   // The host's return order has moved it.
    Returning // The host gave it its next life.
};

enum class LifeStage : uint8_t
{
    Alive,
    Dying,
    Dead
};

// Skyrim's revival calls (37321, 38820) also run on the living. Only an end of death starts a life.
[[nodiscard]] constexpr bool StartsLife(bool aWasDead, bool aDead)
{
    return aWasDead && !aDead;
}

struct DeathObservation
{
    LifeStage stage{};
    ActorLife killer{};
    bool paused{};
    bool storyCamera{};
};

struct DeathScreen
{
    bool visible{};
    PlayerId watching{};
    RecoveryStage stage{};
    uint32_t seconds{};
};
} // namespace Coop
