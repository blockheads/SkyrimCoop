#pragma once
#include <Values/ActorMotion.h>
#include <core/ActorTypes.h>
#include <optional>
#include <variant>

namespace Coop
{
struct MovementReport
{
    ActorSample sample;
    std::optional<MotionChange> edit;
    uint64_t quietSince{};
};

struct MovementHistory
{
    std::optional<MovementReport> sent;
    std::optional<Location> previous;
    bool jumped{};
};

using FallenActor = std::variant<ActorSource, ActorKey>;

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

} // namespace Coop
