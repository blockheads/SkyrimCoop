#pragma once
#include <Wire/Message.h>
#include <Values/Travel.h>

namespace Payloads
{
using Coop::Journey;
using Coop::TravelRequest;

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

struct NotifyPartyTravel final : MessageOf<Payloads::Journey, kNotifyPartyTravel> {};
struct NotifyLeash final : MessageOf<Payloads::Leash, kNotifyLeash> {};
// The leader's queued destination, before loading it. Arrival still reports the actual destination.
struct PartyTravelRequest final : MessageOf<Payloads::TravelRequest, kPartyTravelRequest> {};
