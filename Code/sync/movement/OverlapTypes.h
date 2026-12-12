#pragma once
#include <Values/ActorMotion.h>
#include <algorithm>
#include <map>
#include <set>

namespace Coop
{
// A refresh has no arrival. This signal selects the local capsule (key zero).
inline constexpr uint64_t kLocalArrival = UINT64_MAX;

// Zero denotes this game's player. Copies use their registry generation, never their reusable form number.
struct PlayerCapsule
{
    Location place;
    float radius{};
    uint16_t group{};
    bool follower{};
};
using PlayerCapsules = std::map<uint64_t, PlayerCapsule>;

struct PlayerOverlaps
{
    std::map<std::pair<uint64_t, uint64_t>, Location> spots;
    std::set<std::pair<uint16_t, uint16_t>> groups;
    [[nodiscard]] bool Contains(uint16_t aFirst, uint16_t aSecond) const
    {
        return groups.contains(std::minmax(aFirst, aSecond));
    }
    bool operator==(const PlayerOverlaps&) const = default;
};
} // namespace Coop
