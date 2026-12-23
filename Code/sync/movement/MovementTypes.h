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

// A cell as its game reads it.
struct CellName
{
    uint32_t form{};
    uint32_t world{};
    std::optional<Grid> grid;
};
[[nodiscard]] SubjectId NameCell(const CellName& aCell);
// Where a body is, the same on every game. A worldspace's sky cell (20543) holds that game's high flyers only.
// apUnder is the cell this game has at the position's grid, if any.
[[nodiscard]] SubjectId NamePlace(const CellName& aCell, bool aSky, const CellName* apUnder, float aX, float aY);

struct LocalStep
{
    float x{}, y{}, z{};
    bool operator==(const LocalStep&) const = default;
};
// A walking copy goes aAdvance with its owner and closes its gap over a few frames. Skyrim shows a body up to a physics
// step behind its capsule, so a step across the whole gap asks for part of it twice and overshoots.
[[nodiscard]] LocalStep CopyTranslation(float aX, float aY, float aZ, float aHeading,
                                        const std::optional<LocalStep>& aAdvance);
inline constexpr float kShortStep = .5f;      // a frame's walk, or a gap aside, this small is a standing body's
inline constexpr float kPlaceDistance = 64.f; // a copy this far off its goal is placed there

// Skyrim fitting a standing actor's feet to the ground (43690): its height goes part of the way each frame.
struct FootPlacement
{
    float x{}, y{};
    float from{}, to{};
    float seconds{};
};
[[nodiscard]] float StandingHeight(const FootPlacement& aFeet, const Location& aGoal);
struct RideHeightResult
{
    float height{};
    bool earlyClimb{};
};
// A ridden horse at any write of its place (19790). Its riders take their seats from it before the frame ends.
[[nodiscard]] RideHeightResult RideHeight(float aX, float aY, float aZ, const Location& aGoal, bool aStopped);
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

// Over an outdoor border Skyrim changes the cell of a body set across it (37352). MoveTo takes a rider off its horse.
enum class PlaceCall : uint8_t
{
    SetPosition,
    MoveTo
};

enum class DriveKind : uint8_t
{
    Walk,
    Slide, // an attacker's copy on the way to its pair's mark
    Ride,
    StoppedRide
};
[[nodiscard]] constexpr bool Ridden(DriveKind aKind)
{
    return aKind == DriveKind::Ride || aKind == DriveKind::StoppedRide;
}

// Skyrim fits no feet to the ground on a body out of view (41447), so the write of its place is its last (19790).
[[nodiscard]] constexpr bool HeldAtWrite(DriveKind aKind, bool aInView)
{
    return Ridden(aKind) || !aInView;
}

struct DriveTarget
{
    ActorKey key;
    Location place;
    DriveKind kind{};
    std::optional<LocalStep> advance;
};
enum class TravelStep : uint8_t
{
    Hold,
    Place,
    AirborneRide,
    Drive
};

} // namespace Coop
