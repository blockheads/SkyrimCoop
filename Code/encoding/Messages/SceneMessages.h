#pragma once
#include <Values/Screen.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::ScreenAnswer;
using Coop::ScreenNotice;
using Coop::ScreenChange;
using Coop::ScreenQuestion;
// clang-format off
} // namespace Payloads
struct RequestScreenNotice final : MessageOf<Payloads::ScreenNotice, kRequestScreenNotice> {};
struct RequestScreenAnswer final : MessageOf<Payloads::ScreenAnswer, kRequestScreenAnswer> {};
struct NotifyScreenChange final : MessageOf<Payloads::ScreenChange, kNotifyScreenChange> {};
struct NotifyScreenQuestion final : MessageOf<Payloads::ScreenQuestion, kNotifyScreenQuestion> {};
struct NotifyScreenAnswer final : MessageOf<Payloads::ScreenAnswer, kNotifyScreenAnswer> {};
// clang-format on
