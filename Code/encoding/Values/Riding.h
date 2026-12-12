#pragma once
#include <Values/ActorMotion.h>
#include <Wire/Archive.h>
#include <variant>

namespace Coop
{
struct HorseReport
{
    ActorLife horse;
    std::optional<ActorLife> npc;
    Location place;
    uint64_t tick{};
    template <class T> void Fields(T& a) noexcept
    {
        a(horse, npc, place, tick);
    }
    bool operator==(const HorseReport&) const = default;
};

struct RidePress
{
    ActorLife horse;
    ActorLife rider;
    ActionId rideSeen{};
    uint64_t number{};
    template <class T> void Fields(T& a) noexcept
    {
        a(horse, rider, rideSeen, number);
    }
    bool operator==(const RidePress&) const = default;
};

struct Boarding
{
    ActionId id{};
    ActionId ride{};
    ActorLife horse;
    ActorLife rider;
    PlayerId player{};
    uint64_t press{};
    template <class T> void Fields(T& a) noexcept
    {
        a(id, ride, horse, rider, player, press);
    }
    bool operator==(const Boarding&) const = default;
};

struct Driver
{
    PlayerId player{};
    ActorLife body;
    uint64_t press{};
    template <class T> void Fields(T& a) noexcept
    {
        a(player, body, press);
    }
    bool operator==(const Driver&) const = default;
};

struct Passenger
{
    ActorLife body;
    ActionId boarding{};
    uint64_t seatTick{};
    template <class T> void Fields(T& a) noexcept
    {
        a(body, boarding, seatTick);
    }
    bool operator==(const Passenger&) const = default;
};

struct Free
{
    bool operator==(const Free&) const = default;
};
struct Starting
{
    Driver driver;
    bool operator==(const Starting&) const = default;
};
struct Driven
{
    Driver driver;
    uint64_t seatTick{};
    std::map<PlayerId, Passenger> passengers;
    bool operator==(const Driven&) const = default;
};
struct NpcRide
{
    ActorLife rider;
    bool operator==(const NpcRide&) const = default;
};

struct Horse
{
    ActorLife body;
    ActionId ride{};
    std::variant<Free, Starting, Driven, NpcRide> state;
    template <class T> void Fields(T& a) noexcept
    {
        auto tag = static_cast<uint8_t>(state.index());
        a(body, ride, tag);
        if constexpr (T::kReading)
        {
            if (tag == 1)
                state = Starting{};
            if (tag == 2)
                state = Driven{};
            if (tag == 3)
                state = NpcRide{};
        }
        if (auto* start = std::get_if<Starting>(&state))
            a(start->driver);
        if (auto* driven = std::get_if<Driven>(&state))
            a(driven->driver, driven->seatTick, Wire::List(driven->passengers, 256));
        if (auto* npc = std::get_if<NpcRide>(&state))
            a(npc->rider);
    }
    bool operator==(const Horse&) const = default;
};

enum class SeatOutcome : uint8_t
{
    Refused,
    Seated
};
struct BoardingResult
{
    ActorLife horse;
    ActorLife rider;
    ActionId id{};
    SeatOutcome outcome{};
    uint64_t seatTick{};
    template <class T> void Fields(T& a) noexcept
    {
        a(horse, rider, id, outcome, seatTick);
    }
    bool operator==(const BoardingResult&) const = default;
};

struct RideEnd
{
    ActorLife horse;
    ActorLife rider;
    ActionId action{};
    std::optional<ActorSample> last;
    template <class T> void Fields(T& a) noexcept
    {
        a(horse, rider, action, last);
    }
    bool operator==(const RideEnd&) const = default;
};

enum class RideReason : uint8_t
{
    Unavailable,
    Changed,
    Cancelled
};
struct RideRefusal
{
    RidePress press;
    RideReason reason{};
    template <class T> void Fields(T& a) noexcept
    {
        a(press, reason);
    }
    bool operator==(const RideRefusal&) const = default;
};
} // namespace Coop
