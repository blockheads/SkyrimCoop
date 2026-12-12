#pragma once
#include <Values/WorldCommand.h>
#include <Values/WorldObject.h>
#include <Values/WorldVisual.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::BeastPointChange;
using Coop::HarvestGrant;
using Coop::MarkerAnswer;
using Coop::NpcMove;
using Coop::ObjectClip;
using Coop::ObjectReport;
using Coop::ObjectUse;
using Coop::TrapBlow;
using Coop::TrapTouch;
using Coop::WorldCommand;
using Coop::WorldVisual;
} // namespace Payloads

struct RequestObjectUse final : MessageOf<Payloads::ObjectUse, kRequestObjectUse> {};
struct RequestBeastPoints final : MessageOf<Payloads::BeastPointChange, kRequestBeastPoints> {};
struct RequestWorldCommand final : MessageOf<Payloads::WorldCommand, kRequestWorldCommand> {};
struct RequestNpcMove final : MessageOf<Payloads::NpcMove, kRequestNpcMove> {};
struct RequestTrapTouch final : MessageOf<Payloads::TrapTouch, kRequestTrapTouch> {};
struct NotifyMarkerAnswer final : MessageOf<Payloads::MarkerAnswer, kNotifyMarkerAnswer> {};
struct NotifyObjectState final : MessageOf<Payloads::ObjectReport, kNotifyObjectState> {};
struct NotifyObjectClip final : MessageOf<Payloads::ObjectClip, kNotifyObjectClip> {};
struct NotifyHarvest final : MessageOf<Payloads::HarvestGrant, kNotifyHarvest> {};
struct NotifyTrapBlow final : MessageOf<Payloads::TrapBlow, kNotifyTrapBlow> {};
struct NotifyWorldVisual final : MessageOf<Payloads::WorldVisual, kNotifyWorldVisual> {};
