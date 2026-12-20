#pragma once
#include <Values/Holder.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::BarterResult;
using Coop::GiftOffer;
using Coop::HolderBinding;
using Coop::HolderContents;
using Coop::HolderOpened;
using Coop::HolderRequest;
using Coop::ShopView;
// clang-format off
} // namespace Payloads
struct RequestHolder final : MessageOf<Payloads::HolderRequest, kRequestHolder> {};
struct NotifyHolderContents final : MessageOf<Payloads::HolderContents, kNotifyHolderContents> {};
struct NotifyHolderRoll final : MessageOf<Payloads::HolderContents, kNotifyHolderRoll> {};
struct NotifyHolderOpened final : MessageOf<Payloads::HolderOpened, kNotifyHolderOpened> {};
struct NotifyShop final : MessageOf<Payloads::ShopView, kNotifyShop> {};
struct NotifyBarter final : MessageOf<Payloads::BarterResult, kNotifyBarter> {};
struct NotifyHolderBinding final : MessageOf<Payloads::HolderBinding, kNotifyHolderBinding> {};
struct NotifyGiftMenu final : MessageOf<Payloads::GiftOffer, kNotifyGiftMenu> {};
// clang-format on
