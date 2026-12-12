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

// Local accounts use the same picker, save transfer and install as a Steam visit.
[[nodiscard]] uint16_t Host();
[[nodiscard]] bool Connect(uint16_t aPort);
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
