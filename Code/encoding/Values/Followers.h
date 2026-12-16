#pragma once
#include <Values/Identity.h>

namespace Coop
{
// Only an activation travels towards the host. Membership and orders come from Skyrim.
struct FollowerPress
{
    ActorLife player;
    ActorLife target;
    uint64_t number{};
    template <class T> void Fields(T& a) noexcept
    {
        a(player, target, number);
    }
    bool operator==(const FollowerPress&) const = default;
};

struct PartyFollower
{
    ActorLife body;
    ActorLife leader;
    bool member{};
    bool waiting{};
    template <class T> void Fields(T& a) noexcept
    {
        a(body, leader, member, waiting);
    }
    bool operator==(const PartyFollower&) const = default;
};
} // namespace Coop
