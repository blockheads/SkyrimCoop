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

struct PassengerSeat
{
    ActorLife rider;
    Location place;
    uint64_t tick{};
};

using FallenActor = std::variant<ActorSource, ActorKey>;

struct LocalStep
{
    float x{}, y{}, z{};
    bool operator==(const LocalStep&) const = default;
};
[[nodiscard]] LocalStep CopyTranslation(float aX, float aY, float aZ, float aHeading);

struct DriveGoal
{
    Location place;
    bool stoppedMount{};
    bool operator==(const DriveGoal&) const = default;
};
[[nodiscard]] float CopyHeight(float aX, float aY, float aZ, const DriveGoal& aGoal);

struct DriveTarget
{
    ActorKey key;
    DriveGoal goal;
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

} // namespace Coop
