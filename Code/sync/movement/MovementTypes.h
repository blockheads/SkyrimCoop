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
[[nodiscard]] LocalStep CopyTranslation(float aX, float aY, float aZ, float aHeading, bool aShortStep = false);

// Skyrim fitting a standing actor's feet to the ground (43690): its height goes part of the way each frame.
struct FootPlacement
{
    float x{}, y{};
    float from{}, to{};
    float seconds{};
};
struct StepHeightResult
{
    float height{};
    bool earlyClimb{};
};
[[nodiscard]] StepHeightResult StepHeight(const FootPlacement& aFeet, const Location& aGoal, bool aHasDriver = false,
                                          bool aStopped = false);
// A goal published before the pair began never moves a body in it, a victim's above all.
[[nodiscard]] bool KeepsToClip(bool aPaired, bool aSlides);

struct Controller
{
    ActorKey key;
    Location place;
    bool earlyClimb{};
    bool ragdolled{}; // Knocked down or still getting up. Placing its reference carries the ragdoll along.
    // Skyrim has given it its character controller, after fitting it on entering high process (37618).
    bool controller{true};
    bool seated{}; // In furniture or on a horse, by its own sit state.
};

struct DriveTarget
{
    ActorKey key;
    Location place;
    bool hasDriver{};
    bool slides{}; // an attacker's copy on the way to its pair's mark
    bool shortStep{};
    bool stoppedRide{};
};
enum class TravelStep : uint8_t
{
    Hold,
    Place,
    AirborneRide,
    Drive
};

} // namespace Coop
