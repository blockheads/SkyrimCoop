#pragma once
#include <Values/Sorcery.h>
#include <Wire/Message.h>
namespace Payloads
{
using Coop::AuraState;
using Coop::EffectBurst;
using Coop::HandCast;
using Coop::HealUse;
using Coop::SpellFlight;
using Coop::SpellLanding;
} // namespace Payloads
// clang-format off
struct RequestHandCast final : MessageOf<Payloads::HandCast, kRequestHandCast> {};
struct NotifyHandCast final : MessageOf<Payloads::HandCast, kNotifyHandCast> {};
struct RequestSpellFlight final : MessageOf<Payloads::SpellFlight, kRequestSpellFlight> {};
struct NotifySpellFlight final : MessageOf<Payloads::SpellFlight, kNotifySpellFlight> {};
struct RequestSpellLanding final : MessageOf<Payloads::SpellLanding, kRequestSpellLanding> {};
struct NotifySpellLanding final : MessageOf<Payloads::SpellLanding, kNotifySpellLanding> {};
struct RequestAuraState final : MessageOf<Payloads::AuraState, kRequestAuraState> {};
struct NotifyAuraState final : MessageOf<Payloads::AuraState, kNotifyAuraState> {};
struct RequestEffectBurst final : MessageOf<Payloads::EffectBurst, kRequestEffectBurst> {};
struct NotifyEffectBurst final : MessageOf<Payloads::EffectBurst, kNotifyEffectBurst> {};
struct RequestHealUse final : MessageOf<Payloads::HealUse, kRequestHealUse> {};
struct NotifyHealUse final : MessageOf<Payloads::HealUse, kNotifyHealUse> {};
// clang-format on
