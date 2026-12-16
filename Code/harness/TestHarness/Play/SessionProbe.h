#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace Coop
{
struct JoinPanel;
class NetworkGame;
struct SteamDirectory;
class SteamRoom;
} // namespace Coop

namespace Rml
{
class Context;
}

namespace TestHarness
{
[[nodiscard]] std::optional<nlohmann::json> SessionProbe(std::string_view aCommand, const nlohmann::json& aRequest);

// Between frames, after the production menu has observed the Steam visit. Borrows only for the call.
void ObserveSteam(Coop::SteamDirectory& aSteam, const Coop::SteamRoom& aRoom, const Coop::NetworkGame& aNetwork,
                  const Coop::JoinPanel& aPanel);
// Render thread next to ObserveControlUi. Reads chat and party only on request.
void ObserveSessionUi(Rml::Context& aContext);
} // namespace TestHarness
