#pragma once
#include <Values/ActorMotion.h>
#include <algorithm>
#include <copy/CopyTypes.h>
#include <map>
#include <set>
#include <span>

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
    uint32_t worldspace{};
    bool mounted{};
};
using PlayerCapsules = std::map<uint64_t, PlayerCapsule>;

struct RiderContact
{
    uint64_t registration{};
    ActorLife horse;
    PlayerCapsule mount;
};

struct PlayerOverlaps
{
    std::map<std::pair<uint64_t, uint64_t>, Location> spots;
    std::map<uint64_t, ActorLife> landings;
    std::set<std::pair<uint16_t, uint16_t>> groups;
    [[nodiscard]] bool Contains(uint16_t aFirst, uint16_t aSecond) const
    {
        return groups.contains(std::minmax(aFirst, aSecond));
    }
    bool operator==(const PlayerOverlaps&) const = default;
};

// Players and their followers arrive on top of each other. Any other copy keeps its collision.
[[nodiscard]] bool OverlapsOnArrival(CopyKind aKind, ActorLife aBody, const ActorLife* apFollower);
// A persistent copy can land on another player again on every trip.
[[nodiscard]] bool StartsOverlap(bool aShares, bool aPlaced, bool aArrival);
} // namespace Coop
