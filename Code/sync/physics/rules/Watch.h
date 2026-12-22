#pragma once
#include <physics/BodyTypes.h>

namespace Coop
{
// One local decision per observed body. The reliable track separately states who
// writes it and whether it is moving. A model disappearing is not a new rest.
enum class BodyStage : uint8_t
{
    Watching,
    AwaitingReply,
    Refused,
    ReleasedHere,
    ClaimingThrow,
    ReleasedAway,
    AwaitingSource,
    AxisX,
    AxisY,
    AwaitingPlacement,
    Placed,    // Needs at least one collide step.
    Confirmed, // Contact exists, even if its island cannot sleep yet.
    Settled,
    Missing
};

struct BodyWatch
{
    BodyStage stage{};
    BodyId source;
    uint64_t until{};
};

struct BodyContact
{
    BodyId source;
    ActionId action{}; // A pending push or throw has no grant yet.
};

struct BodyFrameFacts
{
    PlayerId here{};
    bool host{};
    bool owner{};
    uint64_t now{};
    uint64_t model{};
    BodyContact contact;
    uint8_t repairs{}; // places of this rest after it had settled
    bool reached{};    // this game's current 3D model has already shown this track's pose
    bool fresh{};      // first observation of this body (no prior anchor or dropped rest)
};

// How often one rest may place a jointed group again after a wake left it asleep off the rest; then it lies as left.
inline constexpr uint8_t kRestRepairs = 3;

enum class BodyTask : uint8_t
{
    Wait,
    Forget,
    Release,
    Ask,
    Edit,
    KeepAxis,
    SendAxis,
    Record,
    Present,
    Repair, // Present, once more for a settled rest
    Hold
};

struct BodyPlan
{
    BodyTask task{};
    BodyWatch next;
    BodyChange change{};
};

[[nodiscard]] bool PendingAxis(BodyStage aStage);
[[nodiscard]] BodyWatch AfterGrant(BodyWatch aWatch, uint64_t aPendingTick, const BodyTrack& aGrant,
                                   bool aDropped, PlayerId aLocal);
[[nodiscard]] BodyWatch AfterRefusal(BodyWatch aWatch, uint64_t aNow);
[[nodiscard]] BodyStage AfterWrite(BodyStage aStage, BodyWrite aWrite);
// Whether this game's 3D model stays on the track's pose across a new track or sample.
[[nodiscard]] uint64_t ReachedTrack(uint64_t aReached, const BodySample* apPrevious, const BodySample& aNext);
// Record this game's 3D model once an untouched read sits on the track's pose.
[[nodiscard]] uint64_t ReachedRead(uint64_t aReached, const BodyRead& aRead, const BodyTrack& aTrack);
[[nodiscard]] BodyPlan PlanBody(BodyWatch aWatch, const BodyRead& aRead, const BodySample& aAnchor,
                                const BodyTrack* apTrack, const BodyFrameFacts& aFrame);
} // namespace Coop
