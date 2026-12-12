#pragma once
#include <Values/PairedAction.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::Attack;
using Coop::Blow;
using Coop::BodyDrag;
using Coop::Fatality;
using Coop::Pair;
using Coop::PairStep;
// clang-format off
} // namespace Payloads
struct RequestPair final : MessageOf<Payloads::Attack, kRequestPair> {};
struct RequestPairStep final : MessageOf<Payloads::PairStep, kRequestPairStep> {};
struct RequestBlow final : MessageOf<Payloads::Blow, kRequestBlow> {};
struct RequestBodyDrag final : MessageOf<Payloads::BodyDrag, kRequestBodyDrag> {};
struct NotifyPair final : MessageOf<Payloads::Pair, kNotifyPair> {};
struct NotifyPairDeath final : MessageOf<Payloads::Fatality, kNotifyPairDeath> {};
// clang-format on
