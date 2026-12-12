#pragma once

#include <Wire/Message.h>
#include <PartySize.h>
#include <Values/GameId.h>
#include <Values/PlayerDeath.h>
#include <Values/Vector3_NetQuantize.h>
#include <string>
#include <vector>

// A player's character in the party's death state: down or not, in which fall.
struct PartyDeathPlayer
{
    bool operator==(const PartyDeathPlayer&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(SessionId, Generation, Down); }

    uint32_t SessionId{};
    uint32_t Generation{};
    bool Down{};
};

namespace Payloads
{
using Coop::PlayerFall;
using Coop::Recovery;

// A player going down and coming back (docs/design/death.md): a player's game and the host's HostDeath.


// A player's game: its character went down (a new fall, Generation one up) or stood up again after the host's respawn.
struct PlayerDeath
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(SessionId, Generation, Down, KillerId);
    }
    bool operator==(const PlayerDeath&) const noexcept = default;

    uint32_t SessionId{};
    uint32_t Generation{};
    bool Down{};
    uint32_t KillerId{}; // the engine's killer of a fall, by session id (0: none, or not a character)
};

// The host to every player on each change: who is down, whether a standing player fights, the recovery countdown,
// a wipe, and why its reload failed.
struct PartyDeath
{
    // At most a party's players on the wire.
    static constexpr size_t kMaxPlayers = kMaxPartyPlayers;


    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Wire::List(Players, kMaxPlayers), Combat, Wiped, RemainingMs, Error);
    }
    bool operator==(const PartyDeath&) const noexcept = default;

    std::vector<PartyDeathPlayer> Players;
    bool Combat{};
    bool Wiped{};
    uint32_t RemainingMs{};
    std::string Error;
};

// The host to a downed player's game: respawn for that fall beside a standing character, whose spot is Position;
// Slot is its turn among those respawning there at once.
struct PlayerRespawn
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(SessionId, Generation, CellId, WorldSpaceId, Position, Heading, Slot);
    }
    bool operator==(const PlayerRespawn&) const noexcept = default;

    uint32_t SessionId{};
    uint32_t Generation{};
    GameId CellId;
    GameId WorldSpaceId;
    Vector3_NetQuantize Position{};
    float Heading{};
    uint8_t Slot{};
};

// The host to every guest: the party wiped or the host loads a save. The save comes next (as a join's does), unless
// the guest's store holds Save already.
struct PartyReload
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Save); }
    bool operator==(const PartyReload&) const noexcept = default;

    std::string Save; // the image's SHA-256 id
};

// A player went down: to every game, the player's own too, for its chat.
struct PlayerPerished
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(PlayerId, Username, KillerName); }
    bool operator==(const PlayerPerished&) const noexcept = default;

    uint32_t PlayerId{};
    std::string Username;
    std::string KillerName; // another player who killed it (friendly fire), else empty
};
} // namespace Payloads

struct PlayerDeathRequest final : MessageOf<Payloads::PlayerDeath, kPlayerDeathRequest> {};
struct NotifyPartyDeath final : MessageOf<Payloads::PartyDeath, kNotifyPartyDeath> {};
struct NotifyPlayerRespawn final : MessageOf<Payloads::PlayerRespawn, kNotifyPlayerRespawn> {};
struct NotifyPartyReload final : MessageOf<Payloads::PartyReload, kNotifyPartyReload> {};
struct NotifyPlayerPerished final : MessageOf<Payloads::PlayerPerished, kNotifyPlayerPerished> {};
struct RequestPlayerFall final : MessageOf<Payloads::PlayerFall, kRequestPlayerFall> {};
struct NotifyPlayerFall final : MessageOf<Payloads::PlayerFall, kNotifyPlayerFall> {};
struct NotifyRecovery final : MessageOf<Payloads::Recovery, kNotifyRecovery> {};
