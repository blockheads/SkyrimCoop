#include <physics/BodyPrediction.h>

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

namespace BodyPrediction
{
BodyFrame Predict(const BodyFrame& acFrame, float aSeconds, float aGravity) noexcept
{
    const float cSeconds = std::clamp(aSeconds, -kMaxSeconds, kMaxSeconds);
    BodyFrame frame = acFrame;
    const glm::vec3 cGravity = acFrame.Gravity ? glm::vec3(0.f, 0.f, aGravity) : glm::vec3(0.f);
    frame.Position = acFrame.Position + acFrame.LinearVelocity * cSeconds + 0.5f * cGravity * cSeconds * cSeconds;
    frame.LinearVelocity = acFrame.LinearVelocity + cGravity * cSeconds;
    // A world-space angular velocity turns the rotation about its axis.
    const float cSpeed = glm::length(acFrame.AngularVelocity);
    if (cSpeed > 1e-6f)
        frame.Rotation = glm::normalize(glm::angleAxis(cSpeed * cSeconds, acFrame.AngularVelocity / cSpeed) * acFrame.Rotation);
    return frame;
}

Error Between(const BodyFrame& acA, const BodyFrame& acB) noexcept
{
    const float cDot = std::min(1.f, std::abs(glm::dot(acA.Rotation, acB.Rotation)));
    return {glm::distance(acA.Position, acB.Position), 2.f * std::acos(cDot)};
}

Velocities Steer(const BodyRead& acBody, const BodyFrame& acTarget, float aSeconds) noexcept
{
    // Havok moves the centre of mass and turns the body about it (applyHardKeyFrame 62478): the centre is aimed.
    const glm::vec3 cGap = acTarget.Position + acTarget.Rotation * acBody.Center - (acBody.Position + acBody.Rotation * acBody.Center);
    Velocities velocities{acTarget.LinearVelocity + cGap / aSeconds, acTarget.AngularVelocity};
    // The world-space turn from where it is to the frame's, the short way round.
    glm::quat turn = glm::normalize(acTarget.Rotation * glm::inverse(acBody.Rotation));
    if (turn.w < 0.f)
        turn = -turn;
    const float cSin = glm::length(glm::vec3(turn.x, turn.y, turn.z));
    if (cSin > 1e-6f)
        velocities.Angular += glm::vec3(turn.x, turn.y, turn.z) / cSin * (2.f * std::atan2(cSin, turn.w) / aSeconds);
    return velocities;
}

float SteerSeconds(float aLastFrameSeconds) noexcept
{
    return std::clamp(1.5f * aLastFrameSeconds, kSteerSeconds, 0.5f);
}

Velocities Follow(const BodyRead& acBody, const BodyFrame& acTarget, float aLastFrameSeconds) noexcept
{
    // A free fall's arc is the same in every game: joined with its own speed.
    if (acTarget.Gravity)
        return Steer(acBody, acTarget, std::max(SteerSeconds(aLastFrameSeconds), 0.1f));
    // On the ground it heads for where its authority had it and no further: carried on by the target's own speed, it
    // ran ahead of a body slowing down and came back (0.3 to 0.5 units at every stop).
    BodyFrame there = acTarget;
    there.LinearVelocity = there.AngularVelocity = {};
    return Steer(acBody, there, SteerSeconds(aLastFrameSeconds));
}

bool FallsFreely(const glm::vec3& acPreviousVelocity, const glm::vec3& acVelocity, float aSeconds, float aGravity) noexcept
{
    if (aSeconds <= 0.f)
        return false;
    const glm::vec3 cAcceleration = (acVelocity - acPreviousVelocity) / aSeconds;
    // Within a quarter of gravity of falling, on every axis (air drag and damping are small).
    const float cTolerance = std::abs(aGravity) * 0.25f;
    return std::abs(cAcceleration.x) < cTolerance && std::abs(cAcceleration.y) < cTolerance &&
           std::abs(cAcceleration.z - aGravity) < cTolerance;
}
bool NodeLeftBehind(const BodyFrame& acNode, const BodyFrame& acBody) noexcept
{
    const auto cApart = Between(acNode, acBody);
    return cApart.Distance > kLeftBehind || cApart.Angle > kLeftBehindAngle;
}

BodyFrame ThroughOffset(const BodyFrame& acNode, const glm::vec3& acShift, const glm::quat& acTurn) noexcept
{
    return {.Key = acNode.Key, .Position = acNode.Position + acNode.Rotation * acShift, .Rotation = glm::normalize(acNode.Rotation * acTurn)};
}

bool LeftRest(const BodyFrame& acNow, const BodyFrame& acWoke) noexcept
{
    constexpr float cDistance = 2.f;
    constexpr float cAngle = 0.05f;
    const auto cApart = Between(acNow, acWoke);
    return cApart.Distance >= cDistance || cApart.Angle >= cAngle;
}

bool Still::Read(const BodyFrame& acNow, uint64_t aTick) noexcept
{
    const auto cApart = Started ? Between(acNow, Anchor) : Error{kDistance, kAngle};
    if (cApart.Distance >= kDistance || cApart.Angle >= kAngle)
    {
        Anchor = acNow;
        Since = aTick;
        Started = true;
        return false;
    }
    return aTick - Since >= kMs;
}
} // namespace BodyPrediction
