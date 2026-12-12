#pragma once
#include <Values/Identity.h>
#include <core/ActorTypes.h>
#include <map>
#include <memory>
#include <network/ConnectionQuality.h>
#include <string>
#include <vector>

namespace Coop
{
struct InventoryView;
struct CopyView;
namespace LocalPlay
{
[[nodiscard]] bool Active();
void Update();
void BetweenFrames();

// Both session.txt spellings now transfer the host's save.
[[nodiscard]] uint16_t Host(bool = true);
[[nodiscard]] bool Connect(uint16_t aPort, bool = true);
[[nodiscard]] std::string Problem();
[[nodiscard]] bool Installed();
void Disconnect();
[[nodiscard]] bool Finish();
[[nodiscard]] bool Connecting();
[[nodiscard]] std::shared_ptr<const InventoryView> InventoryStatus();
[[nodiscard]] std::shared_ptr<const CopyView> ActorStatus();
[[nodiscard]] std::vector<GraphTime> Played();
[[nodiscard]] Net::WireTotals Totals();
[[nodiscard]] std::map<std::string, uint64_t> SentBytes();
} // namespace LocalPlay
} // namespace Coop
