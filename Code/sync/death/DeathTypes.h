#pragma once
#include <Values/PlayerDeath.h>
#include <Values/Travel.h>
#include <core/ActorTypes.h>
#include <optional>

namespace Coop
{
struct Survivor
{
    PlayerId player{};
    std::optional<Destination> place;
};

struct ReturnTrip
{
    Journey move;
    bool landed{};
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

enum class RecoveryStep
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
