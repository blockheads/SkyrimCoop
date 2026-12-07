#pragma once

#include <Wire/Message.h>
#include <Structs/ActionEvent.h>
#include <Structs/ActorData.h>
#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>
#include <Wire/Buffer.h>
#include <string>

namespace Payloads
{
// The party tether: a player travelled by itself (EnterCellRequest::Travel::kOwn) and everyone else goes where it
// arrived. A game already there stays.
struct PartyTravel
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(CellId, WorldSpaceId, Position, Heading);
    }
    bool operator==(const PartyTravel&) const noexcept = default;

    GameId CellId{};
    GameId WorldSpaceId{}; // empty: an interior
    Vector3_NetQuantize Position{};
    float Heading{}; // the leader's on arrival
};
} // namespace Payloads
struct NotifyPartyTravel final : MessageOf<Payloads::PartyTravel, kNotifyPartyTravel> {};

namespace Payloads
{
// /tpa: a player brought everyone to it; each game goes there even when already in that cell.
struct PartySummon
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Destination, Username); }
    bool operator==(const PartySummon&) const noexcept = default;

    PartyTravel Destination;
    std::string Username; // who summoned
};
} // namespace Payloads
struct NotifyPartySummon final : MessageOf<Payloads::PartySummon, kNotifyPartySummon> {};

namespace Payloads
{
// The soft leash (party-travel.md): a guest outdoors out of the host's loaded grid hears a countdown, then goes to the
// host; back in time, or once the leash no longer applies (a trip, indoors, a player down), the countdown stops.
struct Leash
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Wire::Bits<2>(State), Wire::Bits<8>(Seconds));
        if constexpr (TArchive::kReading)
            if (State > Kind::kBack)
                State = Kind::kOff;
    }
    bool operator==(const Leash&) const noexcept = default;

    enum class Kind : uint8_t
    {
        kOff,  // the countdown stops, nothing said (a trip took over, indoors, a player down)
        kOut,  // out of the host's grid: the countdown starts
        kBack, // back in the host's grid: the countdown stops, and the player is told
    };
    Kind State{Kind::kOff};
    uint8_t Seconds{}; // kOut: the countdown's length
};
} // namespace Payloads
struct NotifyLeash final : MessageOf<Payloads::Leash, kNotifyLeash> {};

namespace Payloads
{
// The native fast-travel time skipped by a guest's calendar, advanced on the host instead.
struct TravelTime
{
    float Hours{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Hours); }
    bool operator==(const TravelTime&) const noexcept = default;
};
} // namespace Payloads
struct TravelTimeRequest final : MessageOf<Payloads::TravelTime, kTravelTimeRequest> {};

// The leader's queued destination, before loading it. Arrival still reports the actual destination.
struct PartyTravelRequest final : MessageOf<Payloads::PartyTravel, kPartyTravelRequest> {};

// /tpa: everyone else comes onto the sender's spot.
struct PartySummonRequest final : MessageOf<Payloads::PartyTravel, kPartySummonRequest> {};

namespace Payloads
{
// A player's game arrived somewhere new (a door, coc, fast travel): its copies of everyone else
// went with the old cell. The host sends it what is there and tells those there about it
// (HostCharacters::OnEnterCell).
struct EnterCell
{
    uint64_t Tick{}; // NotifyCharacterSpawn::Tick
    GameId CellId{};
    GameId WorldSpaceId{}; // empty: an interior
    Vector3_NetQuantize Position{};
    float Heading{}; // the way it faces on arrival (radians clockwise from north): followers face it too
    // How it got here: its own travel, which everyone else follows (NotifyPartyTravel); the party tether's; a
    // travel from before it joined, which neither leads nor follows.
    enum class Travel : uint8_t
    {
        kOwn,
        kTether,
        kBeforeJoining,
    };
    Travel How{Travel::kOwn};
    // The player as it arrives, for the copies others spawn of it now (the host's record of it is from when
    // it joined): its last action, its behaviour graphs' state, its inventory and values.
    ActionEvent LatestAction{};
    std::string GraphState{};
    ActorData Data{};

    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Tick, CellId, WorldSpaceId, Position, Heading, Wire::Bits<8>(How), LatestAction, GraphState, Data);
    }
    bool operator==(const EnterCell&) const noexcept = default;
};
} // namespace Payloads
struct EnterCellRequest final : MessageOf<Payloads::EnterCell, kEnterCellRequest> {};

namespace Payloads
{
struct SetWaypoint
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Position, WorldSpaceFormID); }
    bool operator==(const SetWaypoint&) const noexcept = default;

    Vector3_NetQuantize Position;
    GameId WorldSpaceFormID;
};
} // namespace Payloads
struct NotifySetWaypoint final : MessageOf<Payloads::SetWaypoint, kNotifySetWaypoint> {};

struct RequestSetWaypoint final : MessageOf<Payloads::SetWaypoint, kRequestSetWaypoint> {};

namespace Payloads
{
struct RemoveWaypoint
{
    template <class TArchive> void Fields(TArchive&) noexcept
    {
    }
    bool operator==(const RemoveWaypoint&) const noexcept = default;
};
} // namespace Payloads
struct NotifyRemoveWaypoint final : MessageOf<Payloads::RemoveWaypoint, kNotifyRemoveWaypoint> {};

struct RequestRemoveWaypoint final : MessageOf<Payloads::RemoveWaypoint, kRequestRemoveWaypoint> {};
