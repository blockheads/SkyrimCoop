#pragma once
#include <Values/ScriptActions.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::ScriptAction;
using Coop::ScriptMenu;
// clang-format off
} // namespace Payloads
struct RequestScriptAction final : MessageOf<Payloads::ScriptAction, kRequestScriptAction> {};
struct NotifyScriptMenu final : MessageOf<Payloads::ScriptMenu, kNotifyScriptMenu> {};
// clang-format on
