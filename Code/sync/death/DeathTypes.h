#pragma once
#include <Values/PlayerDeath.h>
#include <core/ActorTypes.h>
#include <optional>
#include <travel/TravelTypes.h>

namespace Coop
{
enum class CasterRecovery : uint8_t
{
    Stop,
    Stand,
    Renew,
    RestoreGraph
};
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

enum class LifeStage : uint8_t
{
    Alive,
    Dying,
    Dead
};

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
