#pragma once

#include <nlohmann/json_fwd.hpp>

namespace Coop
{
struct PacketView;
}

namespace TestHarness
{
// Every NotifyBodySetting this game sends or receives for chosen objects, with its time: which motion and place a
// guest was told, and when (physics.md, a loose item a world script keyframes).
void ObserveSettings(const Coop::PacketView& aPacket);
[[nodiscard]] nlohmann::json BodySettings(const nlohmann::json& aRequest);
} // namespace TestHarness
