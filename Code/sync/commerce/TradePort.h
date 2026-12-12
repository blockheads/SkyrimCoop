#pragma once
#include <holders/HolderTypes.h>

namespace Coop
{
struct TradePort
{
    virtual ~TradePort() = default;
    virtual void OpenTrade(const HolderTarget& aMerchant) = 0;
    virtual void CloseTrade() = 0;
};
} // namespace Coop
