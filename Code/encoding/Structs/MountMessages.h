#pragma once

#include <Wire/Message.h>
#include <Structs/ActorWhereabouts.h>
#include <Structs/BodyFrame.h>
#include <Structs/GameId.h>
#include <Structs/GraphOps.h>
#include <Structs/Inventory.h>
#include <Structs/Perks.h>
#include <Structs/Recipe.h>
#include <Structs/RecordPart.h>
#include <Structs/ScriptValue.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <algorithm>
#include <array>
#include <optional>

namespace Payloads
{
struct Mount
{
    bool operator==(const Mount&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(RiderId, MountId); }

    uint32_t RiderId{};
    uint32_t MountId{};
};
} // namespace Payloads

struct NotifyMount final : MessageOf<Payloads::Mount, kNotifyMount> {};
// To a game whose player boarded a horse nobody else drives: its player gets off.
struct NotifyMountRefused final : MessageOf<Payloads::Mount, kNotifyMountRefused> {};
// A player asks for a seat on a horse another player drives; NotifyBoard: the host gave it one (its game seats it).
struct BoardRequest final : MessageOf<Payloads::Mount, kBoardRequest> {};
struct NotifyBoard final : MessageOf<Payloads::Mount, kNotifyBoard> {};
// A passenger got off (the host's rule alone).
struct UnboardRequest final : MessageOf<Payloads::Mount, kUnboardRequest> {};
// A rider got off a horse that stays ridden (a passenger, or a driver handing over): its copy off on every other game.
struct NotifyUnboard final : MessageOf<Payloads::Mount, kNotifyUnboard> {};
// A rider got off (its mount's give-back follows, ActorGiveBackRequest); NotifyDismount: its copy off everywhere.
struct DismountRequest final : MessageOf<Payloads::Mount, kDismountRequest> {};
struct NotifyDismount final : MessageOf<Payloads::Mount, kNotifyDismount> {};
