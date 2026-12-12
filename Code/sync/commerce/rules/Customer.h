#pragma once
#include <commerce/TradeTypes.h>
#include <copy/CopyTypes.h>
#include <inventory/InventoryTypes.h>

namespace Coop
{
[[nodiscard]] bool CanDirectTrade(const TradeOrder& aOrder, const Taker& aCustomer, const ActorRole* apMerchant);
} // namespace Coop
