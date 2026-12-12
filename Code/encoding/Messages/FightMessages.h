#pragma once
#include <Values/Fight.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::Strike;
using Coop::Fight;
// clang-format off
} // namespace Payloads
struct RequestStrike final : MessageOf<Payloads::Strike, kRequestStrike> {};
struct RequestFight final : MessageOf<Payloads::Fight, kRequestFight> {};
struct NotifyStrike final : MessageOf<Payloads::Strike, kNotifyStrike> {};
struct NotifyFight final : MessageOf<Payloads::Fight, kNotifyFight> {};
// clang-format on
