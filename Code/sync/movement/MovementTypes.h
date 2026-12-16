#pragma once
#include <Values/ActorMotion.h>
#include <copy/CopyTypes.h>
#include <core/ActorTypes.h>
#include <deque>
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

// The difference between an already displayed guess and the path a late point now describes.
struct Correction
{
    uint64_t start{};
    uint64_t duration{};
    float x{}, y{}, z{}, yaw{}, pitch{};
    bool operator==(const Correction&) const = default;
};

// One actor's received path on this game's playback clock. It always holds a point.
struct PathTrack
{
    MotionState state;
    std::deque<ActorSample> points;
    bool jump{}; // The next placement lands here instead of walking.
    Correction correction{};
    std::optional<Location> predicted;
    ActorKey landed{};
    bool attached{};
};

using FallenActor = std::variant<ActorSource, ActorKey>;

struct LocalStep
{
    float x{}, y{}, z{};
    bool operator==(const LocalStep&) const = default;
};
[[nodiscard]] LocalStep CopyTranslation(float aX, float aY, float aZ, float aHeading);

struct StepHeightResult
{
    float height{};
    bool earlyClimb{};
};
[[nodiscard]] StepHeightResult StepHeight(float aX, float aY, float aZ, const Location& aGoal, bool aHasDriver = false);

// A copy as Skyrim's movement job finds it.
struct StepSeen
{
    bool paired{}, goal{}, sameCell{}, controller{};
};
enum class MoveStep : uint8_t
{
    Native,
    Hold,
    Place,
    Walk
};
[[nodiscard]] MoveStep DecideMoveStep(const StepSeen& aSeen, float aDelta);

struct HeightSeen
{
    bool sameCell{}, knocked{}, seated{}, paired{}, dead{};
};
[[nodiscard]] bool CanCorrectHeight(const HeightSeen& aSeen);

struct FallenBody
{
    SubjectId cell{};
    std::optional<CopyKind> copy;
    bool lying{}; // Its loaded ragdoll is at rest on this game.
};
enum class FallenStep : uint8_t
{
    Wait,
    Follow,
    Shift
};
[[nodiscard]] FallenStep DecideFallenMove(const FallenBody& aSeen, const Location& aPlace);

struct Controller
{
    ActorKey key;
    Location place;
    bool earlyClimb{};
};

struct DriveTarget
{
    ActorKey key;
    Location place;
    bool hasDriver{};
};
enum class TravelStep : uint8_t
{
    Hold,
    Place,
    Drive
};

} // namespace Coop
