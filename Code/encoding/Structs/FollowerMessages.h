#pragma once

#include <Wire/Message.h>
#include <Wire/Serialization.h>

namespace Payloads
{
struct FollowerTrade
{
    uint32_t NpcId{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(NpcId); }
    bool operator==(const FollowerTrade&) const noexcept = default;
};
} // namespace Payloads
struct NotifyFollowerTrade final : MessageOf<Payloads::FollowerTrade, kNotifyFollowerTrade> {};

namespace Payloads
{
struct FollowerTradeClosed
{
    uint32_t NpcId{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(NpcId); }
    bool operator==(const FollowerTradeClosed&) const noexcept = default;
};
} // namespace Payloads
struct FollowerTradeClosedRequest final : MessageOf<Payloads::FollowerTradeClosed, kFollowerTradeClosedRequest> {};
