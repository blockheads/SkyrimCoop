#pragma once

#include <nlohmann/json_fwd.hpp>
#include <string_view>

namespace Coop
{
class NetworkGame;
struct PacketView;
}

namespace TestHarness
{
void ObserveExchange(const Coop::PacketView& aPacket);
void StopExchanges();
[[nodiscard]] nlohmann::json Exchanges(const Coop::NetworkGame* apSession, std::string_view aOp);
} // namespace TestHarness
