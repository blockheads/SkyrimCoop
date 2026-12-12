#pragma once
#include <Values/Identity.h>
#include <Values/TimeModel.h>

namespace Coop
{
enum class RestAction : uint8_t
{
    Start,
    Ready,
    Cancel,
    Withdraw // The initiating menu closed before the host's reply arrived.
};

struct RestInput
{
    RestAction action{};
    uint64_t id{}; // Start and Withdraw use the player's choice number. Ready and Cancel use the host's rest id.
    uint32_t hours{};
    bool sleep{};

    template <class T> void Fields(T& a) noexcept
    {
        a(action, id, hours, sleep);
    }
    bool operator==(const RestInput&) const = default;
};

enum class RestPhase : uint8_t
{
    Opening,
    Running,
    Finished,
    Refused
};

// Only the host produces these. Every step is absolute, including the final interrupted step.
struct RestState
{
    ActionId id{};
    PlayerId starter{};
    uint64_t choice{};
    uint32_t hours{};
    bool sleep{};
    RestPhase phase{};
    uint32_t remaining{};
    TimeModel calendar;

    template <class T> void Fields(T& a) noexcept
    {
        a(id, starter, choice, hours, sleep, phase, remaining, calendar);
    }
    bool operator==(const RestState&) const = default;
};
} // namespace Coop
