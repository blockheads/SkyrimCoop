#pragma once
#include <Values/ActorPresentation.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::ActorFactions;
using Coop::ActorLife;
using Coop::ActorRecord;
using Coop::ActorReport;
using Coop::AttributeChanges;
using Coop::ActorRetirement;
// clang-format off
} // namespace Payloads
struct RequestActorReport final : MessageOf<Payloads::ActorReport, kRequestActorReport> {};
struct RequestNpcRefresh final : MessageOf<Payloads::ActorLife, kRequestNpcRefresh> {};
struct RequestActorFactions final : MessageOf<Payloads::ActorFactions, kRequestActorFactions> {};
struct RequestRetireActor final : MessageOf<Payloads::ActorRetirement, kRequestRetireActor> {};
struct NotifyActorRecord final : MessageOf<Payloads::ActorRecord, kNotifyActorRecord> {};
struct NotifyActorFactions final : MessageOf<Payloads::ActorFactions, kNotifyActorFactions> {};
struct NotifyRetireActor final : MessageOf<Payloads::ActorRetirement, kNotifyRetireActor> {};
struct NotifyPlayerLife final : MessageOf<Payloads::ActorLife, kNotifyPlayerLife> {};
struct RequestAttributes final : MessageOf<Payloads::AttributeChanges, kRequestAttributes> {};
struct NotifyAttributes final : MessageOf<Payloads::AttributeChanges, kNotifyAttributes> {};
// clang-format on
