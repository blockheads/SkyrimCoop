#pragma once
#include <travel/TravelTypes.h>

namespace Coop
{
enum class LeashStep : uint8_t
{
    Wait,
    Start,
    Warn,
    Back,
    Clear,
    Recall
};

[[nodiscard]] std::optional<uint64_t> LeashDeadline(const Leash& aLeash);

// Only a guest can be out. The host's life state does not alter the loaded land.
[[nodiscard]] LeashStep DecideLeash(const Leash& aLeash, const Traveler& aGuest, const Landscape& aMap, bool aEnabled,
                                    bool aJoining, bool aTraveling, uint64_t aNow);
[[nodiscard]] int Countdown(uint64_t aSince, uint64_t aNow);
} // namespace Coop
