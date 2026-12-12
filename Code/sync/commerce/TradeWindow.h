#pragma once
#include <commerce/TradePort.h>
#include <commerce/TradeTypes.h>
#include <core/GameLoop.h>

struct NotifyMessage;
namespace Coop
{
class TradeWindow
{
  public:
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    [[nodiscard]] std::optional<ActorLife> Merchant() const
    {
        return m_pending ? m_pending->merchant : std::nullopt;
    }
    void Present(GameLoop, TradePort& aPort, ActorLife aLocal, const std::optional<HolderTarget>& aMerchant);

  private:
    std::optional<TradeOrder> m_pending;
};
} // namespace Coop
