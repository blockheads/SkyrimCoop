#pragma once
#include <Values/Map.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::MapChange;
using Coop::MapRequest;
} // namespace Payloads

struct RequestMapChange final : MessageOf<Payloads::MapRequest, kRequestMapChange> {};
struct NotifyMapChange final : MessageOf<Payloads::MapChange, kNotifyMapChange> {};
