#include <core/rules/Location.h>
#include <movement/rules/Overlap.h>

namespace Coop
{
namespace
{
bool OnSpot(const Location& aHere, const Location& aSpot)
{
    // ArrivalStack's one step. Check height too so a different floor never shares the exemption.
    return aHere.cell == aSpot.cell && ValidLocation(aHere) &&
           std::hypot(aHere.x - aSpot.x, aHere.y - aSpot.y, aHere.z - aSpot.z) < 60.f;
}

bool Touching(const PlayerCapsule& aFirst, const PlayerCapsule& aSecond)
{
    return std::hypot(aFirst.place.x - aSecond.place.x, aFirst.place.y - aSecond.place.y) <=
           aFirst.radius + aSecond.radius;
}

void Share(PlayerOverlaps& aResult, const PlayerCapsule& aFirst, const PlayerCapsule& aSecond)
{
    // A 3D rebuild can temporarily remove either controller or change its group.
    if (aFirst.group && aSecond.group && aFirst.group != aSecond.group)
        aResult.groups.insert(std::minmax(aFirst.group, aSecond.group));
}
} // namespace

PlayerOverlaps DecideOverlaps(const PlayerOverlaps& aPrevious, const PlayerCapsules& aPlayers, uint64_t aArriving,
                              std::span<const RiderContact> aContacts)
{
    PlayerOverlaps result;
    result.spots = aPrevious.spots;
    const uint64_t key = aArriving == kLocalArrival ? 0 : aArriving;
    if (const auto it = aPlayers.find(key); aArriving && it != aPlayers.end())
    {
        const auto& arriving = it->second;
        for (const auto& [id, other] : aPlayers)
        {
            if (id == key || (arriving.follower && other.follower) || !OnSpot(other.place, arriving.place))
                continue;
            // A copy can spawn at exactly the player's feet before either controller exists.
            if (Touching(arriving, other))
                result.spots.insert_or_assign(std::minmax(id, key), arriving.place);
        }
    }

    std::erase_if(result.spots, [&](const auto& aRow) {
        const auto& [pair, spot] = aRow;
        const auto first = aPlayers.find(pair.first);
        const auto second = aPlayers.find(pair.second);
        if (first == aPlayers.end() || second == aPlayers.end())
            return true;
        const auto& a = first->second;
        const auto& b = second->second;
        if (!OnSpot(a.place, spot) || !OnSpot(b.place, spot) || !OnSpot(a.place, b.place))
            return true;
        if (a.radius > 0 && b.radius > 0 && !Touching(a, b))
            return true;
        Share(result, a, b);
        return false;
    });
    // A passenger can drop a full saddle height and still stand inside the horse.
    // Compare their current footprints. The horse can move away before the rider does.
    for (const auto& [id, horse, mount] : aContacts)
    {
        const auto it = aPlayers.find(id);
        if (it == aPlayers.end())
            continue;
        const auto& rider = it->second;
        const bool outdoors = rider.worldspace && rider.worldspace == mount.worldspace;
        if ((!outdoors && rider.place.cell != mount.place.cell) || !ValidLocation(rider.place) ||
            !ValidLocation(mount.place))
            continue;
        if (rider.radius > 0 && mount.radius > 0 && !Touching(rider, mount))
            continue;
        result.landings.emplace(id, horse);
        Share(result, rider, mount);
    }
    return result;
}
} // namespace Coop
