#pragma once
#include <Wire/Message.h>
#include <Values/PlayerDeath.h>

namespace Payloads
{
using Coop::PlayerFall;
using Coop::Recovery;
} // namespace Payloads
struct RequestPlayerFall final : MessageOf<Payloads::PlayerFall, kRequestPlayerFall> {};
struct NotifyPlayerFall final : MessageOf<Payloads::PlayerFall, kNotifyPlayerFall> {};
struct NotifyRecovery final : MessageOf<Payloads::Recovery, kNotifyRecovery> {};
