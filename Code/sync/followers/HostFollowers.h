#pragma once

#include <followers/State.h>
#include <cstdint>
#include <vector>

struct HostPlayers;
struct HostCharacters;
struct HostDeath;
struct HostFollowersGame;

// Shared vanilla slots, with a stable desired member and a temporary standing-party fallback.
struct HostFollowers
{
    HostFollowers(const HostPlayers&, const HostCharacters&, const HostDeath&, const HostFollowersGame&) noexcept;
    void Update(uint64_t aTick) noexcept;

  private:
    const HostPlayers& m_players;
    const HostCharacters& m_characters;
    const HostDeath& m_death;
    const HostFollowersGame& m_game;
    struct Pending
    {
        Followers::Order Order;
        uint64_t Until{};
    };
    std::vector<Pending> m_pending;
};
