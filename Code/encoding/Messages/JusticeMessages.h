#pragma once
#include <Values/Justice.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::BountyLine;
using Coop::LockCaught;
using Coop::Offence;
using Coop::PartyCrime;
using Coop::ServedTime;
// clang-format off
} // namespace Payloads
struct RequestOffence final : MessageOf<Payloads::Offence, kRequestOffence> {};
struct NotifyPartyCrime final : MessageOf<Payloads::PartyCrime, kNotifyPartyCrime> {};
struct NotifyBountyLine final : MessageOf<Payloads::BountyLine, kNotifyBountyLine> {};
struct NotifyLockCaught final : MessageOf<Payloads::LockCaught, kNotifyLockCaught> {};
struct NotifyServedTime final : MessageOf<Payloads::ServedTime, kNotifyServedTime> {};
// clang-format on
