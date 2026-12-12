#pragma once
#include <Values/ScriptActions.h>
#include <Values/Sight.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::BodyCall;
using Coop::ScriptAction;
using Coop::ScriptMenu;
using Coop::SightCheck;
using Coop::SightReport;
// clang-format off
} // namespace Payloads
struct RequestScriptAction final : MessageOf<Payloads::ScriptAction, kRequestScriptAction> {};
struct NotifyBodyCall final : MessageOf<Payloads::BodyCall, kNotifyBodyCall> {};
struct NotifyScriptMenu final : MessageOf<Payloads::ScriptMenu, kNotifyScriptMenu> {};
struct NotifyCheckSight final : MessageOf<Payloads::SightCheck, kNotifyCheckSight> {};
struct RequestReportSight final : MessageOf<Payloads::SightReport, kRequestReportSight> {};
// clang-format on
