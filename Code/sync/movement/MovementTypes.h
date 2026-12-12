#pragma once
#include <Values/ActorMotion.h>
#include <core/ActorTypes.h>
#include <optional>

namespace Coop
{
struct MovementReport
{
    ActorSample sample;
    std::optional<MotionChange> edit;
};

struct Controller
{
    ActorKey key;
    Location place;
};
enum class TravelStep : uint8_t
{
    Hold,
    Place,
    Drive
};

struct PlaybackTime
{
    uint64_t now{};
    uint64_t tick{};
    uint64_t delay{};
};
struct Arrival
{
    uint64_t now{};
    uint64_t stamp{};
};
} // namespace Coop
