#pragma once
#include <physics/BodyGroupTypes.h>
#include <physics/BodyTypes.h>
#include <optional>

namespace Coop
{
void SupportHold(BodyCommand& aCommand, const BodyRead& aRead, const Pose& aPose);

struct BodyObservation
{
    PlayerId here{};
    bool host{};
    bool owner{};
    bool released{};
    bool moved{};
    bool newObject{};
    bool settling{};
    bool contact{};
    bool reached{}; // this game's current 3D model has already shown this rest's pose
};

// A wake is a hint to watch. An actual displacement or push is what starts a stream.
[[nodiscard]] std::optional<BodyChange> ObserveBody(const BodyRead& aRead, const BodyTrack* apTrack,
                                                     const BodyObservation& aFacts);
[[nodiscard]] bool InMotion(const BodySample& aSample);
// A reference following its own node is the body's motion, not a placement: only a mark made outside that, or a
// follow that left the reference away from its node (the engine's fall rescue), places it.
inline constexpr float kFollowApart = 1.f;
[[nodiscard]] bool ReferencePlaced(const BodyRead& aRead);
} // namespace Coop
