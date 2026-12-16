#pragma once
#include <Values/Conversation.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::ConversationUpdate;
using Coop::DialogueVote;
using Coop::NpcSpeech;
// clang-format off
} // namespace Payloads
struct RequestDialogueVote final : MessageOf<Payloads::DialogueVote, kRequestDialogueVote> {};
struct NotifyConversation final : MessageOf<Payloads::ConversationUpdate, kNotifyConversation> {};
struct NotifyNpcSpeech final : MessageOf<Payloads::NpcSpeech, kNotifyNpcSpeech> {};
// clang-format on
