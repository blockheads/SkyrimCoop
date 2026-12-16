#pragma once
#include <Values/Arrival.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::EntryStatus;
using Coop::Reload;
// clang-format off
} // namespace Payloads
struct RequestEntry final : MessageOf<Payloads::EntryStatus, kRequestEntry> {};
struct NotifyEntry final : MessageOf<Payloads::EntryStatus, kNotifyEntry> {};
struct NotifyReload final : MessageOf<Payloads::Reload, kNotifyReload> {};
// clang-format on
