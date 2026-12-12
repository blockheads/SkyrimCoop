#include <Messages/HolderMessages.h>
#include <commerce/TradeWindow.h>
#include <utility>

namespace Coop
{
void TradeWindow::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* window = MessageAs<NotifyTradeWindow>(aNotice))
        m_pending = TradeOrder{{}, window->customer, window->merchant};
}

void TradeWindow::Present(GameLoop, TradePort& aPort, ActorLife aLocal, const std::optional<HolderTarget>& aMerchant)
{
    // A later forced close replaces an open before submitting either to the native menu queue.
    const auto order = std::exchange(m_pending, {});
    if (!order || order->character != aLocal)
        return;
    if (!order->merchant)
        aPort.CloseTrade();
    else if (aMerchant && aMerchant->id == HolderId{order->merchant->actor, order->merchant->life})
        aPort.OpenTrade(*aMerchant);
}
} // namespace Coop
