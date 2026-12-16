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
};

// A wake is a hint to watch. An actual displacement or push is what starts a stream.
[[nodiscard]] std::optional<BodyChange> ObserveBody(const BodyRead& aRead, const BodyTrack* apTrack,
                                                     const BodyObservation& aFacts);
[[nodiscard]] bool InMotion(const BodySample& aSample);
} // namespace Coop
