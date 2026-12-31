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
    // This player's game runs the actor, in the life named.
    [[nodiscard]] bool OwnedBy(PlayerId aPlayer, ActorLife aBody) const
    {
        return owner == aPlayer && body == aBody;
    }
    // This player's own living character.
    [[nodiscard]] bool PlayedBy(PlayerId aPlayer, ActorLife aBody) const
    {
        return player && alive && OwnedBy(aPlayer, aBody);
    }
    // Of a kill move under way.
    [[nodiscard]] bool IsVictim() const
    {
        return use && use->role == Role::Victim;
    }
};
} // namespace Coop
