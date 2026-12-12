#include <travel/rules/Leash.h>
#include <travel/rules/Travel.h>

namespace Coop
{
std::optional<uint64_t> LeashDeadline(const Leash& aLeash)
{
    switch (aLeash.phase)
    {
    case Leash::Phase::Grace:
        return aLeash.since + 2000;
    case Leash::Phase::Counting:
        return aLeash.since + 10000;
    case Leash::Phase::Returning:
        return aLeash.since + 15000;
    case Leash::Phase::Free:
        return {};
    }
    return {};
}

LeashStep DecideLeash(const Leash& aLeash, const Traveler& aGuest, const Landscape& aMap, bool aEnabled,
                      bool aJoining, bool aTraveling, uint64_t aNow)
{
    using Phase = Leash::Phase;
    const auto due = LeashDeadline(aLeash);
    // A join follows the host even indoors or with the leash disabled.
    if (aJoining && aGuest.alive && !aTraveling)
        return aLeash.phase == Phase::Returning && due && aNow < *due ? LeashStep::Wait : LeashStep::Recall;
    if (!aEnabled || !aGuest.alive || !aGuest.here || !aMap.space || aMap.cells.empty() ||
        aGuest.here->space != aMap.space || aTraveling)
        return LeashStep::Clear;
    if (InLandscape(aMap, *aGuest.here))
        return aLeash.phase == Phase::Counting ? LeashStep::Back : LeashStep::Clear;

    if (!due)
        return LeashStep::Start;
    if (aNow < *due)
        return LeashStep::Wait;
    return aLeash.phase == Phase::Grace ? LeashStep::Warn : LeashStep::Recall;
}

int Countdown(uint64_t aSince, uint64_t aNow)
{
    const auto spent = aNow >= aSince ? (aNow - aSince) / 1000 : 0;
    return spent < 10 ? 10 - static_cast<int>(spent) : 0;
}
} // namespace Coop
