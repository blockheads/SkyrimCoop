#pragma once
#include <core/rules/Body.h>
#include <cstddef>
#include <optional>

namespace Coop
{
struct BodyFacts
{
    PlayerId host{};
    PlayerId sender{};
    bool eligible{};
    bool handBusy{};
    bool sourceMoving{};
    // For an actor, the current life must agree with the dead/alive phase.
    PlayerId owner{};
    bool dead{};
    // For a loose object, the host has observed these parts in the world.
    std::size_t parts{};
    const LooseItem* item{};
    ActionId barrier{};
    ActionId joinedAt{};
    bool returning{};
    ActionId latestRest{};
    bool indoors{}; // Between the track's cell and the edit's there is only a door.
};

[[nodiscard]] bool AcceptBodySample(const BodyTrack* apTrack, PlayerId aWriter, const BodySample& aSample,
                                    bool aIndoors);
[[nodiscard]] std::optional<BodyTrack> DecideBody(const BodyFacts& aFacts, const BodyTrack* apTrack,
                                                   const BodyEdit& aEdit);
[[nodiscard]] BodyTrack SetDown(BodySample aSample, PlayerId aHost);
} // namespace Coop
