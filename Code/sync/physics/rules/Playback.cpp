#include <algorithm>
#include <cmath>
#include <core/rules/Body.h>
#include <core/rules/Location.h>
#include <physics/rules/Observe.h>
#include <physics/rules/Playback.h>

namespace Coop
{
namespace
{
float Squared(BodyVector aVector)
{
    return aVector.x * aVector.x + aVector.y * aVector.y + aVector.z * aVector.z;
}

BodyVector Difference(BodyVector aLeft, BodyVector aRight)
{
    return {aLeft.x - aRight.x, aLeft.y - aRight.y, aLeft.z - aRight.z};
}

float Dot(BodyRotation aLeft, BodyRotation aRight)
{
    return aLeft.x * aRight.x + aLeft.y * aRight.y + aLeft.z * aRight.z + aLeft.w * aRight.w;
}

BodyVector Blend(BodyVector a, BodyVector b, float t)
{
    return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t), std::lerp(a.z, b.z, t)};
}

BodyRotation Product(BodyRotation a, BodyRotation b)
{
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
            a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

// This share of a turn, the short way round.
BodyRotation Part(BodyRotation aTurn, float aShare)
{
    const float sine = std::sqrt(aTurn.x * aTurn.x + aTurn.y * aTurn.y + aTurn.z * aTurn.z);
    if (sine < 1e-6f)
        return {0, 0, 0, 1};
    const float half = std::atan2(sine, std::abs(aTurn.w)) * aShare;
    const float scale = std::copysign(std::sin(half) / sine, aTurn.w);
    return {aTurn.x * scale, aTurn.y * scale, aTurn.z * scale, std::cos(half)};
}

bool FreeFlight(const RigidPose& a, const RigidPose& b, float seconds)
{
    // Check both endpoint velocities and the actual travel. Contacts and a
    // bounce must never be rounded into an arc above the floor.
    constexpr float gravity = -9.8f / 0.0142875f;
    const auto dv = Difference(b.linear, a.linear);
    const auto tolerance = -0.25f * gravity * seconds;
    if (seconds > 1 || std::abs(dv.z - gravity * seconds) >= tolerance ||
        std::abs(dv.x) >= tolerance || std::abs(dv.y) >= tolerance)
        return false;
    const float dz = b.position.z - a.position.z;
    return std::abs(dz - (a.linear.z + b.linear.z) * seconds / 2) < 0.5f;
}

BodyVector Turn(BodyRotation a, BodyRotation b, float aSeconds)
{
    // b * inverse(a), in world space. q and -q describe the same facing.
    const BodyVector axis{b.x * a.w - b.w * a.x - b.y * a.z + b.z * a.y,
                          b.y * a.w - b.w * a.y - b.z * a.x + b.x * a.z,
                          b.z * a.w - b.w * a.z - b.x * a.y + b.y * a.x};
    const float sine = std::sqrt(Squared(axis));
    if (sine < 1e-6f)
        return {};
    const float cosine = Dot(a, b);
    const float speed = std::copysign(2 * std::atan2(sine, std::abs(cosine)) / (aSeconds * sine), cosine);
    return {axis.x * speed, axis.y * speed, axis.z * speed};
}
} // namespace

bool SamePose(const BodySample& aLeft, const BodySample& aRight, float aDistance, float aAngle)
{
    if (aLeft.id != aRight.id || aLeft.phase != aRight.phase || !Adjoins(aLeft.root, aRight.root) ||
        aLeft.parts.size() != aRight.parts.size())
        return false;
    const float cosine = std::cos(aAngle * 0.5f);
    for (size_t i = 0; i < aLeft.parts.size(); ++i)
    {
        const auto& a = aLeft.parts[i];
        const auto& b = aRight.parts[i];
        if (Squared(Difference(a.position, b.position)) > aDistance * aDistance ||
            std::abs(Dot(a.rotation, b.rotation)) < cosine)
            return false;
    }
    return true;
}

bool StillToSleep(uint8_t aMotionType, float aSpeed, float aTurnSpeed) noexcept
{
    // hkpMotion::MotionType: 1-3, 6 dynamic; 7 character (62447, sleeps with its island in 61507/62264); 4 keyframed, 5 fixed.
    const bool sleeps = aMotionType == 1 || aMotionType == 2 || aMotionType == 3 || aMotionType == 6 || aMotionType == 7;
    return sleeps && aSpeed < 2.f && aTurnSpeed < 0.1f;
}

bool QuietBody(const BodySample& aAnchor, const BodySample& aNow)
{
    // Measure cumulative drift from the last different pose, never just two adjoining frames.
    return aNow.tick >= aAnchor.tick && aNow.tick - aAnchor.tick >= 1000 && SamePose(aAnchor, aNow);
}

bool SendBody(const BodySample& aLast, const BodySample& aNow)
{
    if (aNow.tick <= aLast.tick)
        return false;
    const auto elapsed = aNow.tick - aLast.tick;
    if (elapsed >= 250)
        return true;
    if (elapsed < 16)
        return false;
    if (elapsed >= 45 && !SamePose(aLast, aNow, 0.05f, 0.002f))
        return true;
    for (size_t i = 0; i < std::min(aLast.parts.size(), aNow.parts.size()); ++i)
        if (Squared(Difference(aLast.parts[i].linear, aNow.parts[i].linear)) >= 30.f * 30.f)
            return true;
    return false;
}

std::optional<BodySample> HoldStill(const BodySample& aLast, const BodySample& aNext)
{
    constexpr uint64_t kSendGapMs = 45; // SendBody's interval for a moving body
    constexpr uint64_t kFrameMs = 16;
    if (aNext.tick <= aLast.tick || aNext.tick - aLast.tick <= kSendGapMs || InMotion(aLast) || !InMotion(aNext) ||
        aLast.parts.size() != aNext.parts.size())
        return {};
    auto hold = aLast;
    hold.tick = aNext.tick - kFrameMs;
    return hold;
}

bool AwaitFirstPoint(const BodySample& aSeen, bool aResting, uint64_t aFirst, uint64_t aTick)
{
    return !aResting && aFirst > aTick && !InMotion(aSeen);
}

BodySample BodyAt(const BodySample& aFirst, const BodySample& aNext, uint64_t aTick)
{
    if (aTick >= aNext.tick || aFirst.tick >= aNext.tick)
        return aNext;
    if (aTick <= aFirst.tick || aFirst.id != aNext.id || aFirst.parts.size() != aNext.parts.size())
        return aFirst;
    const float t = static_cast<float>(aTick - aFirst.tick) / static_cast<float>(aNext.tick - aFirst.tick);
    auto result = aFirst;
    result.tick = aTick;
    const auto& from = aFirst.root;
    const auto& to = aNext.root;
    if (from.cell != to.cell && Adjoins(from, to))
    {
        auto& root = result.root;
        root.x = std::lerp(from.x, to.x, t);
        root.y = std::lerp(from.y, to.y, t);
        root.z = std::lerp(from.z, to.z, t);
        root.cell = GridOf(root.x, root.y) == GridOf(from.x, from.y) ? from.cell : to.cell;
    }
    for (size_t i = 0; i < result.parts.size(); ++i)
    {
        const auto& a = aFirst.parts[i];
        const auto& b = aNext.parts[i];
        result.parts[i] = {Blend(a.position, b.position, t), Blend(a.rotation, b.rotation, t),
                           Blend(a.linear, b.linear, t), Blend(a.angular, b.angular, t)};
        const auto seconds = static_cast<float>(aNext.tick - aFirst.tick) / 1000.f;
        if (aFirst.phase == BodyPhase::Loose && FreeFlight(a, b, seconds))
            result.parts[i].position.z += (a.linear.z - b.linear.z) * seconds * t * (1.f - t) / 2;
    }
    return result;
}

bool HoldKnock(uint8_t aState) noexcept
{
    return aState == 1 || aState == 3;
}

// The graph gets first use of a replayed event between frames. Physics observes the resulting
// knock state and fills in a missing transition. If the body led, NeedsBodyChange skips that
// transition when its event arrives. Only body playback corrects the individual bones.
KnockStep ReplayKnock(BodyPhase aSeen, BodyPhase aGoal, bool aIssued)
{
    if (aSeen == BodyPhase::Standing && (aGoal == BodyPhase::Down || aGoal == BodyPhase::Rising) && !aIssued)
        return KnockStep::Knock;
    if (aSeen == BodyPhase::Down)
    {
        if (aGoal == BodyPhase::Down || aGoal == BodyPhase::Dead) // Its own death may come a moment later.
            return KnockStep::Hold;
        if (aGoal == BodyPhase::Rising || aGoal == BodyPhase::Standing)
            return KnockStep::Rise;
    }
    return {};
}

bool SingleBody(const BodySample& aSample)
{
    return aSample.phase == BodyPhase::Loose && aSample.parts.size() == 1;
}

std::optional<Fall> FollowFall(std::optional<Fall> aFall, const FallFacts& aFacts)
{
    const bool lies = aFacts.knock >= 1 && aFacts.knock <= 4;
    if (!aFacts.copy || aFacts.dead || !lies || aFacts.step == KnockStep::Rise)
        return {};
    if (aFacts.step == KnockStep::Knock || aFacts.step == KnockStep::Hold)
        return Fall{.seen = true};
    if (aFacts.event && !aFall)
        return Fall{.told = aFacts.now};
    if (aFall && !aFall->seen && aFacts.now - aFall->told > kToldFallMs)
        return {};
    // Its owner's body was here and gives no order any more: the fall is over.
    if (aFall && aFall->seen && aFacts.read)
        return {};
    return aFall;
}

bool JointedGroup(const BodySample& aSample)
{
    return aSample.phase == BodyPhase::Dead || (aSample.phase == BodyPhase::Loose && aSample.parts.size() > 1);
}

BodyWrite FollowGroup(const BodyRead& aSeen, const BodySample& aGoal, bool aFirst, bool aRest, bool aPlaced,
                      uint64_t aElapsed, bool aFinal)
{
    const auto& seen = aSeen.sample;
    if (seen.parts.empty() || !Adjoins(seen.root, aGoal.root) || seen.parts.size() != aGoal.parts.size() ||
        aSeen.held)
        return {};
    const bool near = SamePose(seen, aGoal, 1.f, 0.05f);
    if (!aRest)
        return aFirst && !SamePose(seen, aGoal, 64.f, 4.f) ? BodyWrite::Place : BodyWrite::Steer;

    // A place clears contacts. Give clutter a collide step before sleeping it. A jointed group needs its entire pose
    // and sleep in one step: its joints move it off the pose otherwise.
    // Within 2 s of the rest it is placed again; then it settles as it lies.
    const bool jointed = JointedGroup(seen);
    // One loose body: steered within the window, then put exactly on its rest asleep, once (dc4d621a2's RestPlacer
    // held it there for 2 s). Exactly on it and asleep, nothing more.
    if (SingleBody(seen))
    {
        // On it (or after that one place, aElapsed counted from it): its sleep, tried within the window. A push off
        // it is CorrectRest's.
        if (aFinal || SamePose(seen, aGoal, kExactDistance, kExactAngle))
            return aSeen.awake && (!(aPlaced || aFinal) || aElapsed < kSettleMs) ? BodyWrite::Sleep : BodyWrite::None;
        if (aPlaced)
            return SamePose(seen, aGoal) || aElapsed >= kSettleMs ? BodyWrite::PlaceAsleep : BodyWrite::Steer;
        if (SamePose(seen, aGoal))
            return BodyWrite::PlaceAsleep;
    }
    if (aPlaced)
    {
        if (!SamePose(seen, aGoal))
            return !jointed ? BodyWrite::Steer : aElapsed < kSettleMs ? BodyWrite::PlaceAsleep : BodyWrite::None;
        return aSeen.awake && aElapsed < kSettleMs ? BodyWrite::Sleep : BodyWrite::None;
    }
    if (!aSeen.awake && SamePose(seen, aGoal))
        return {};
    if (!near && aElapsed < 300 && SamePose(seen, aGoal, 64.f, 4.f))
        return BodyWrite::Steer;
    if (jointed)
        return BodyWrite::PlaceAsleep;
    return SamePose(seen, aGoal) ? BodyWrite::Sleep : BodyWrite::Place;
}

bool PlaysHold(bool aHeldHere, bool aShown, bool aPlaying) noexcept
{
    return aHeldHere || aShown || !aPlaying;
}

bool CorrectRest(const BodyRead& aSeen, const BodySample& aGoal, ActionId aRestAction, uint64_t aElapsed,
                 uint8_t aCorrections)
{
    const auto& seen = aSeen.sample;
    return aCorrections < kRestCorrections && aElapsed < kSettleMs && aGoal.action == aRestAction && !aSeen.held &&
           SingleBody(seen) && seen.parts.size() == aGoal.parts.size() && !InMotion(seen) && !SamePose(seen, aGoal);
}

bool RepairRest(const BodyRead& aSeen, const BodySample& aGoal)
{
    const auto& seen = aSeen.sample;
    return !aSeen.held && SingleBody(seen) && seen.parts.size() == aGoal.parts.size() && !InMotion(seen) &&
           !SamePose(seen, aGoal);
}

BodySample TakeUp(const FlightStart& aStart, const BodySample& aGoal, uint64_t aNow)
{
    const auto elapsed = aNow - std::min(aNow, aStart.at);
    const auto count = aGoal.parts.size();
    if (elapsed >= kTakeUpMs || aStart.seen.parts.size() != count || aStart.goal.parts.size() != count)
        return aGoal;
    const float left = 1.f - static_cast<float>(elapsed) / static_cast<float>(kTakeUpMs);
    auto result = aGoal;
    for (size_t i = 0; i < count; ++i)
    {
        const auto& seen = aStart.seen.parts[i];
        const auto& goal = aStart.goal.parts[i];
        const auto gap = Difference(seen.position, goal.position);
        auto& part = result.parts[i];
        part.position = {part.position.x + gap.x * left, part.position.y + gap.y * left, part.position.z + gap.z * left};
        const auto turn = Product(seen.rotation, {-goal.rotation.x, -goal.rotation.y, -goal.rotation.z, goal.rotation.w});
        part.rotation = Product(Part(turn, left), part.rotation);
    }
    return result;
}

std::vector<RigidPose> SteerGroup(const BodySample& aSeen, const BodySample& aGoal, float aFrame)
{
    // Never coast through the newest point. A long step must not carry us past it.
    const float seconds = std::clamp(1.5f * aFrame, 0.05f, 0.5f);
    auto result = aGoal.parts;
    for (size_t i = 0; i < std::min(result.size(), aSeen.parts.size()); ++i)
    {
        const auto gap = Difference(result[i].position, aSeen.parts[i].position);
        // Ease a registration gap into the stream. A falling limb already travelling
        // faster than this can still catch up at up to 1.5 times its reported speed.
        const float speed = std::max(200.f, 1.5f * std::sqrt(Squared(result[i].linear)));
        const float travel = std::max(seconds, std::sqrt(Squared(gap)) / speed);
        result[i].linear = {gap.x / travel, gap.y / travel, gap.z / travel};
        result[i].angular = Turn(aSeen.parts[i].rotation, result[i].rotation, seconds);
    }
    return result;
}
} // namespace Coop
