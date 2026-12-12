#pragma once
#include <Values/Holdings.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::AliasEdit;
using Coop::AliasMoved;
using Coop::AliasStack;
using Coop::AliasTake;
using Coop::Amount;
using Coop::DressItem;
using Coop::Grab;
using Coop::LooseItem;
using Coop::ObservedAlias;
using Coop::Pose;
using Coop::Quantity;
using Coop::Release;
using Coop::Report;
using Coop::Stock;
using Coop::Take;
using Coop::Taken;
using Coop::Trade;
using Coop::Unavailable;
// clang-format off
} // namespace Payloads
struct RequestAliasEdit final : MessageOf<Payloads::ObservedAlias, kRequestAliasEdit> {};
struct NotifyDress final : MessageOf<Payloads::DressItem, kNotifyDress> {};
struct NotifyAliasEdit final : MessageOf<Payloads::AliasEdit, kNotifyAliasEdit> {};
struct RequestTake final : MessageOf<Payloads::Take, kRequestTake> {};
struct RequestGrab final : MessageOf<Payloads::Grab, kRequestGrab> {};
struct RequestRelease final : MessageOf<Payloads::Release, kRequestRelease> {};
struct RequestPose final : MessageOf<Payloads::Pose, kRequestPose> {};
struct RequestAlias final : MessageOf<Payloads::AliasTake, kRequestAlias> {};
struct RequestTrade final : MessageOf<Payloads::Trade, kRequestTrade> {};
struct RequestAmount final : MessageOf<Payloads::Report, kRequestAmount> {};
struct NotifyLooseItem final : MessageOf<Payloads::LooseItem, kNotifyLooseItem> {};
struct NotifyTaken final : MessageOf<Payloads::Taken, kNotifyTaken> {};
struct NotifyUnavailable final : MessageOf<Payloads::Unavailable, kNotifyUnavailable> {};
struct NotifyQuantity final : MessageOf<Payloads::Quantity, kNotifyQuantity> {};
struct NotifyAmount final : MessageOf<Payloads::Amount, kNotifyAmount> {};
struct NotifyPose final : MessageOf<Payloads::Pose, kNotifyPose> {};
struct NotifyAlias final : MessageOf<Payloads::AliasStack, kNotifyAlias> {};
struct NotifyAliasMoved final : MessageOf<Payloads::AliasMoved, kNotifyAliasMoved> {};
struct NotifyStock final : MessageOf<Payloads::Stock, kNotifyStock> {};
// clang-format on
