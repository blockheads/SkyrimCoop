#pragma once
#include <Values/PartyTools.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::ChatSubmission;
using Coop::MemberChange;
using Coop::PartyDifficulty;
using Coop::PartySpeech;
// clang-format off
} // namespace Payloads
struct RequestChatLine final : MessageOf<Payloads::ChatSubmission, kRequestChatLine> {};
struct RequestDifficulty final : MessageOf<Payloads::PartyDifficulty, kRequestDifficulty> {};
struct NotifyChatLine final : MessageOf<Payloads::PartySpeech, kNotifyChatLine> {};
struct NotifyPartyMember final : MessageOf<Payloads::MemberChange, kNotifyPartyMember> {};
struct NotifyDifficulty final : MessageOf<Payloads::PartyDifficulty, kNotifyDifficulty> {};
// clang-format on
