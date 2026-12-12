#pragma once
#include <Values/ActorPresentation.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::ActorLife;
using Coop::ActorRecord;
using Coop::ActorReport;
// clang-format off
} // namespace Payloads
struct RequestActorReport final : MessageOf<Payloads::ActorReport, kRequestActorReport> {};
struct RequestRetireActor final : MessageOf<Payloads::ActorLife, kRequestRetireActor> {};
struct NotifyActorRecord final : MessageOf<Payloads::ActorRecord, kNotifyActorRecord> {};
struct NotifyRetireActor final : MessageOf<Payloads::ActorLife, kNotifyRetireActor> {};
struct NotifyPlayerLife final : MessageOf<Payloads::ActorLife, kNotifyPlayerLife> {};
// clang-format on
