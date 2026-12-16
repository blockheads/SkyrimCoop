#pragma once
#include <Values/Identity.h>
#include <optional>

namespace Coop
{
enum class Role : uint8_t
{
    Driving,
    Ridden,
    Boarding,
    Passenger,
    Attacker,
    Victim
};

struct Claim
{
    Role role{};
    ActionId action{};
    bool operator==(const Claim&) const = default;
};

struct ActorFacts
{
    ActorLife body{};
    PlayerId owner{};
    bool player{};
    bool alive{};
    std::optional<Claim> use;
};
} // namespace Coop
