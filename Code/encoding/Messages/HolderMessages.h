#pragma once
#include <Values/Holder.h>
#include <Wire/Message.h>

namespace Payloads
{
struct TradeWindow
{
    Coop::ActorLife customer;
    std::optional<Coop::ActorLife> merchant;
    template <class T> void Fields(T& a) noexcept
    {
        a(customer, merchant);
    }
    bool operator==(const TradeWindow&) const = default;
};

using Coop::BarterResult;
using Coop::ShopView;
using Coop::HolderContents;
using Coop::HolderRequest;
// clang-format off
} // namespace Payloads
struct RequestHolder final : MessageOf<Payloads::HolderRequest, kRequestHolder> {};
struct NotifyHolderContents final : MessageOf<Payloads::HolderContents, kNotifyHolderContents> {};
struct NotifyShop final : MessageOf<Payloads::ShopView, kNotifyShop> {};
struct NotifyBarter final : MessageOf<Payloads::BarterResult, kNotifyBarter> {};
struct NotifyTradeWindow final : MessageOf<Payloads::TradeWindow, kNotifyTradeWindow> {};
// clang-format on
