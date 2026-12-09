#pragma once

#include <Wire/Message.h>
#include <Values/BodyFrame.h>
#include <Values/ActorWhereabouts.h>
#include <Values/GameId.h>

namespace Payloads
{
struct Mount
{
    bool operator==(const Mount&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(RiderId, MountId); }

    uint32_t RiderId{};
    uint32_t MountId{};
};

// A ride's end, with where its rider's game left the mount: the host's game, taking it back, puts it there.
struct Dismount
{
    bool operator==(const Dismount&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(RiderId, MountId, Whereabouts); }

    uint32_t RiderId{};
    uint32_t MountId{};
    ActorWhereabouts Whereabouts;
};
} // namespace Payloads

// A rider's game says its get-on began again (the engine retried it); NotifyMount: who rides what, also at a ride's start.
struct MountRequest final : MessageOf<Payloads::Mount, kMountRequest> {};
struct NotifyMount final : MessageOf<Payloads::Mount, kNotifyMount> {};
// To a game whose player boarded a horse nobody else drives: its player gets off.
struct NotifyMountRefused final : MessageOf<Payloads::Mount, kNotifyMountRefused> {};
// A player asks for a seat on a horse another player drives; NotifyBoard: the host gave it one (its game seats it).
struct BoardRequest final : MessageOf<Payloads::Mount, kBoardRequest> {};
struct NotifyBoard final : MessageOf<Payloads::Mount, kNotifyBoard> {};
// A passenger got off (the host's rule alone).
struct UnboardRequest final : MessageOf<Payloads::Mount, kUnboardRequest> {};
// A passenger got off a horse that stays ridden: its copy off on every other game.
struct NotifyUnboard final : MessageOf<Payloads::Mount, kNotifyUnboard> {};
// A rider got off, its ride's hold let go right after; NotifyDismount: the ride over (its hold ended), its copy off
// everywhere and the mount the host's again.
struct DismountRequest final : MessageOf<Payloads::Dismount, kDismountRequest> {};
struct NotifyDismount final : MessageOf<Payloads::Dismount, kNotifyDismount> {};
