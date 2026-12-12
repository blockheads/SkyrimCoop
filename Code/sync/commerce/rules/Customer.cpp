#include <commerce/rules/Customer.h>

namespace Coop
{
bool CanDirectTrade(const TradeOrder& aOrder, const Taker& aCustomer, const ActorRole* apMerchant)
{
    if (aOrder.character != aCustomer.body)
        return false;
    if (!aOrder.merchant)
        return true;
    return aCustomer.alive && apMerchant && !apMerchant->player && apMerchant->alive &&
           apMerchant->body == *aOrder.merchant;
}
} // namespace Coop
