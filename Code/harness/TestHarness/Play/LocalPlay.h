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
void Update();
void BetweenFrames();

[[nodiscard]] uint16_t Host();
[[nodiscard]] bool Connect(uint16_t aPort);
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
