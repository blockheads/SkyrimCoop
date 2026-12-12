#pragma once
#include <Values/Holder.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::HolderContents;
using Coop::HolderRequest;
// clang-format off
} // namespace Payloads
struct RequestHolder final : MessageOf<Payloads::HolderRequest, kRequestHolder> {};
struct NotifyHolderContents final : MessageOf<Payloads::HolderContents, kNotifyHolderContents> {};
// clang-format on
