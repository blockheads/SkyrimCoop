#pragma once
#include <Values/PlayerStat.h>
#include <Values/ScriptActions.h>
#include <Values/ScriptPlacement.h>
#include <Values/Sight.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::BodyCall;
using Coop::PlayerStat;
using Coop::ScriptAction;
using Coop::ScriptMenu;
using Coop::ScriptPlace;
using Coop::ScriptPlaced;
using Coop::SightCheck;
using Coop::SightReport;
using Coop::StatResult;
// clang-format off
} // namespace Payloads
struct RequestScriptPlace final : MessageOf<Payloads::ScriptPlace, kRequestScriptPlace> {};
struct NotifyScriptPlaced final : MessageOf<Payloads::ScriptPlaced, kNotifyScriptPlaced> {};
struct RequestScriptAction final : MessageOf<Payloads::ScriptAction, kRequestScriptAction> {};
struct NotifyBodyCall final : MessageOf<Payloads::BodyCall, kNotifyBodyCall> {};
struct NotifyScriptMenu final : MessageOf<Payloads::ScriptMenu, kNotifyScriptMenu> {};
struct NotifyCheckSight final : MessageOf<Payloads::SightCheck, kNotifyCheckSight> {};
struct RequestReportSight final : MessageOf<Payloads::SightReport, kRequestReportSight> {};
struct NotifyPlayerStat final : MessageOf<Payloads::PlayerStat, kNotifyPlayerStat> {};
struct RequestStatResult final : MessageOf<Payloads::StatResult, kRequestStatResult> {};
// clang-format on
