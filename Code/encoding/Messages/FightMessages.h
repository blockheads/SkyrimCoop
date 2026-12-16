#pragma once
#include <Values/Fight.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::Strike;
using Coop::Fight;
using Coop::KillCredit;
// clang-format off
} // namespace Payloads
struct RequestStrike final : MessageOf<Payloads::Strike, kRequestStrike> {};
struct RequestFight final : MessageOf<Payloads::Fight, kRequestFight> {};
struct NotifyStrike final : MessageOf<Payloads::Strike, kNotifyStrike> {};
struct NotifyFight final : MessageOf<Payloads::Fight, kNotifyFight> {};
struct NotifyKillCredit final : MessageOf<Payloads::KillCredit, kNotifyKillCredit> {};
// clang-format on
