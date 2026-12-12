#pragma once
#include <Values/Identity.h>
#include <memory>
#include <network/ConnectionQuality.h>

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
[[nodiscard]] Net::WireTotals Totals();
} // namespace LocalPlay
} // namespace Coop
