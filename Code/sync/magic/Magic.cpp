#include <Messages/CopyMessages.h>
#include <Messages/SorceryMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <magic/Magic.h>
#include <magic/rules/Casting.h>
#include <magic/rules/Channels.h>
#include <magic/rules/Effects.h>
#include <utility>

namespace Coop
{
bool MagicCallbacks::CanInfluence(SpellSide aFrom, SpellSide aTo, ControlEffect aControl)
{
    return Coop::CanInfluence(aFrom, aTo, aControl);
}
SpellLandingStep MagicCallbacks::Landing(const LandingFacts& aFacts)
{
    return JudgeLanding(aFacts);
}
CastingStep MagicCallbacks::Casting(const CastFacts& aCast, std::span<const std::optional<PrivacyFacts>> aEffects)
{
    return ShowSpell(aCast, aEffects);
}
ShotStep MagicCallbacks::Shot(SpellSide aSide, bool aChannel, bool aGuest, bool aRemote, bool aScripted)
{
    return JudgeShot(aSide, aChannel, aGuest, aRemote, aScripted);
}
bool MagicCallbacks::CanLaunch(const SpellFlight& aShot, bool aChannel, bool aExplodes)
{
    return CanReplayShot(aShot, aChannel, aExplodes);
}
bool MagicCallbacks::Flash(bool aHasArt, bool aNoHit, bool aPersist, float aDuration, bool aFireAndForget)
{
    return FlashVisual(aHasArt, aNoHit, aPersist, aDuration, aFireAndForget);
}
bool MagicCallbacks::Personal(const PrivacyFacts& aEffect)
{
    return PersonalEffect(aEffect);
}
bool MagicCallbacks::PublishesFlash(bool aStarts, bool aFlash, bool aPersonal, CombatSide aBody)
{
    return Coop::PublishesFlash(aStarts, aFlash, aPersonal, aBody);
}
bool MagicCallbacks::ReadsSpellBook(SpellSide aBody)
{
    return Coop::ReadsSpellBook(aBody);
}
HeldAnswer MagicCallbacks::Held(const AuraState* apState, ActorLife aBody, const EffectQuery& aQuery)
{
    return FindHeldEffect(apState, aBody, aQuery);
}
bool MagicCallbacks::ClearsTraining(const AuraState& aState, SpellSide aBody)
{
    return Coop::ClearsTraining(aState, aBody);
}
bool MagicCallbacks::SkipsCastCheck(ActorMode aMode)
{
    return Coop::SkipsCastCheck(aMode);
}
bool MagicCallbacks::MayStartCast(ActorMode aMode)
{
    return Coop::MayStartCast(aMode);
}
bool MagicCallbacks::ReportsInterrupt(SpellSide aCaster)
{
    return Coop::ReportsInterrupt(aCaster);
}
bool MagicCallbacks::BlocksSummon(std::optional<bool> aGuest)
{
    return Coop::BlocksSummon(aGuest);
}
SpellSide MagicCallbacks::Author(SpellSide aCaster, bool aHitSpell, bool aSelf)
{
    return LandingAuthor(aCaster, aHitSpell, aSelf);
}
bool MagicCallbacks::LandsHere(SpellLandingStep aStep)
{
    return Coop::LandsHere(aStep);
}
LandingCheck MagicCallbacks::Check(const LandingTarget& aTarget)
{
    return CheckLanding(aTarget);
}
SpellResult MagicCallbacks::Landed(bool aCaster, bool aSelf, int32_t aHostileEffects)
{
    return LandedResult(aCaster, aSelf, aHostileEffects);
}
std::optional<float> MagicCallbacks::HealShare(const HealFacts& aFacts)
{
    return Coop::HealShare(aFacts);
}
std::optional<float> MagicCallbacks::PracticeAward(const PracticeFacts& aFacts)
{
    return Coop::PracticeAward(aFacts);
}

void Magic::Report(const CopyView& aView, uint64_t aNow)
{
    // Capture once per caster between frames, ahead of every batch of reliable hits.
    const auto events = m_input->events.Drain();
    Observe(aView, aNow, events);
    for (const auto& event : events)
    {
        if (!m_session.AcceptingInput())
            continue;
        if (const auto* cast = std::get_if<HandCast>(&event))
            m_session.Send(MessageFrom<RequestHandCast>(*cast));
        else if (const auto* shot = std::get_if<SpellFlight>(&event))
            m_session.Send(MessageFrom<RequestSpellFlight>(*shot));
        else if (const auto* landing = std::get_if<SpellLanding>(&event))
            m_session.Send(MessageFrom<RequestSpellLanding>(*landing));
        else if (const auto* use = std::get_if<HealUse>(&event))
        {
            auto report = *use;
            report.number = ++m_heals;
            m_session.Send(MessageFrom<RequestHealUse>(report));
        }
        else if (const auto* flash = std::get_if<EffectBurst>(&event))
            m_session.Send(MessageFrom<RequestEffectBurst>(*flash));
    }
}

void Magic::Stop(SpellHand aHand)
{
    if (const auto current = m_channels.extract(aHand); current && current.mapped().binding)
        m_stop.push_back(current.mapped().cast);
}

void Magic::OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aView)
{
    if (!m_port)
        return;
    if (const auto* body = MessageAs<NotifyRetireActor>(aNotice))
    {
        for (uint8_t hand = 0; hand < 4; ++hand)
            Stop({body->actor, hand});
        m_seen.erase(body->actor);
        if (m_copies.erase(body->actor))
            m_published.reset();
        if (const auto shown = m_shown.extract(body->actor); shown && shown.mapped().installed)
            m_remove.push_back(std::move(shown.mapped()));
    }
    if (const auto* cast = MessageAs<NotifyHandCast>(aNotice))
    {
        const SpellHand key{cast->caster.actor, cast->hand};
        const auto* channel = Find(m_channels, key);
        const auto route = ReceiveCast(aView, *cast, channel ? &channel->cast : nullptr);
        if (route != CastRoute::Ignore)
            Stop(key);
        if (route == CastRoute::Hold)
            m_channels[key] = {*cast};
        if (route == CastRoute::Once || route == CastRoute::ReplaceOnce)
            m_pending.push_back({*cast});
    }
    if (const auto* shot = MessageAs<NotifySpellFlight>(aNotice))
        m_pending.push_back({*shot});
    if (const auto* effect = MessageAs<NotifySpellLanding>(aNotice))
        m_pending.push_back({*effect});
    if (const auto* use = MessageAs<NotifyHealUse>(aNotice))
        m_pending.push_back({*use});
    if (const auto* flash = MessageAs<NotifyEffectBurst>(aNotice))
        m_pending.push_back({*flash});
    if (const auto* state = MessageAs<NotifyAuraState>(aNotice); state && ShownElsewhere(aView, state->body))
    {
        auto& shown = m_shown[state->body.actor];
        shown.needed = MergeTraining(shown.needed, Find(m_copies, state->body.actor), *state);
        shown.check = 0;
        m_copies[state->body.actor] = *state;
        m_published.reset();
    }
}

void Magic::BeforeRetirement(GameLoop)
{
    if (!m_port)
        return;
    // Resolve against the previous frame while the retiring actor is still registered.
    for (const auto& cast : std::exchange(m_stop, {}))
        m_port->Stop(cast);
    for (const auto& shown : std::exchange(m_remove, {}))
        m_port->Present({shown.binding.body}, shown.drawn);
}

void Magic::Shutdown(GameLoop aLoop, bool aReplaced)
{
    if (!m_port)
        return;
    if (!aReplaced)
    {
        BeforeRetirement(aLoop);
        for (const auto& [key, channel] : m_channels)
            if (channel.binding)
                m_port->Stop(channel.cast);
        for (const auto& [id, shown] : m_shown)
            if (shown.installed)
                m_port->Present({shown.binding.body}, shown.drawn);
    }
    m_port->Clear(*m_input, aReplaced);
    m_port = nullptr;
}
} // namespace Coop
