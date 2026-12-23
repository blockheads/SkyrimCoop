#include <AI/AIProcess.h>
#include <BSCore/LockOrder.h>
#include <Misc/SubtitleManager.h>
#include <PlayerCharacter.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#if COOP_TEST_HARNESS
#include <adapters/Diagnostics/Outcomes.h>
#endif
#include <adapters/Dialogue/Conversations.h>
#include <array>
#include <dialogue/DialogueTypes.h>

namespace Coop::Native
{
namespace
{
thread_local bool s_playing;

ActorSource Source(ActorLife aLife, const Actor& aActor)
{
    return {aLife, aActor.formID, aActor.GetHandle().handle.iBits};
}
} // namespace

bool Conversations::SetTarget(const LineCause& aCause)
{
    const auto speaker = Resolve(aCause.speaker);
    const auto player = Resolve(aCause.character);
    if (!speaker.Get() || !player.Get())
        return false;
    m_target.store(std::make_shared<const Target>(
        Target{aCause, Source(aCause.speaker, *speaker.Get()), Source(aCause.character, *player.Get())}));
    return true;
}

void Conversations::Face(const LineCause& aCause)
{
    if (!SetTarget(aCause))
        return;
    const auto speaker = Resolve(aCause.speaker);
    const auto player = Resolve(aCause.character);
    if (speaker.Get() && speaker.Get()->currentProcess && player.Get())
    {
        ENGINE_FUNCTION(look, 39465);
        look(speaker.Get()->currentProcess, player.Get());
    }
}

void Conversations::Look(AIProcess* apProcess, TESObjectREFR* apTarget, Engine::SignatureOf<39465>* apReal)
{
    const auto target = m_target.load();
    if (target && apTarget == PlayerCharacter::Get())
    {
        const Reference speaker(target->speaker);
        const Reference player(target->player);
        if (speaker.Get() && speaker.Get()->currentProcess == apProcess && player.Get())
        {
            const LockOrder::ChangedCall mark;
            return apReal(apProcess, player.Get());
        }
    }
    apReal(apProcess, apTarget);
}

bool Conversations::Rotate(Actor* apActor, Engine::SignatureOf<38011>* apReal)
{
    const bool turns = apReal(apActor);
    auto* process = apActor ? apActor->currentProcess : nullptr;
    auto* high = process ? process->highProcess : nullptr;
    if (turns || !high || !high->talkingToPC)
        return turns;
    const auto target = m_target.load();
    if (!target || target->speaker.form != apActor->formID || target->speaker.handle != apActor->GetHandle().handle.iBits)
        return turns;
    const Reference player(target->player);
    if (!m_decide.turn(turns, high->talkingToPC, player.Get() && player.Get() == process->GetHeadTrackTarget()))
        return turns;
    const ScopedSet release(high->talkingToPC, false);
    const LockOrder::ChangedCall mark;
    return apReal(apActor);
}

bool Conversations::SuppressUpdate(Actor* apActor) const
{
    // A deleted placed speaker can still get a dialogue update with no AIProcess (39373).
    return apActor && !apActor->currentProcess && m_input() != nullptr;
}

bool Conversations::Capture(Actor* apActor, SpeechPart aPart, const char* apText, bool& aForce)
{
    if (s_playing || !apActor)
        return false;
    const auto input = m_input();
    if (!input || !input->CanAct())
        return false;
    if (m_actors.Mode(apActor) != ActorMode::Local)
        return true;
    const auto roster = m_roster.Read();
    if (roster && roster->host == roster->local && apActor != PlayerCharacter::Get())
    {
        const auto actor = Identify(apActor, *roster);
        const auto target = m_target.load();
        if (target && actor == target->cause.speaker)
        {
            ++m_response;
            aForce = true;
        }
        if (actor.actor != SubjectId{} && apText && *apText)
            input->Speech({actor, aPart, apText, aForce});
    }
    return false;
}

bool Conversations::Voice(Actor* apActor, const char* apFile)
{
    bool force{};
    if (Capture(apActor, SpeechPart::Voice, apFile, force) || (apActor && !apActor->currentProcess && m_input()))
        return true;
#if COOP_TEST_HARNESS
    if (const auto* observe = g_outcomeObserver.load(); observe && apActor && apFile)
        observe->voice(apActor->formID, apFile, s_playing);
#endif
    return false;
}

bool Conversations::Subtitle(TESObjectREFR* apActor, const char* apText, bool& aForce)
{
    return apActor && apActor->formType == Actor::Type &&
           Capture(static_cast<Actor*>(apActor), SpeechPart::Subtitle, apText, aForce);
}

void Conversations::Hear(const NpcSpeech& aSpeech)
{
    const auto roster = m_roster.Read();
    if (!roster || roster->local == roster->host || !roster->copies.contains(aSpeech.speaker.actor))
        return;
    const auto speaker = Resolve(aSpeech.speaker);
    auto* actor = speaker.Get();
    if (!actor || m_actors.Mode(actor) != ActorMode::Copy || OtherPlayer(actor))
        return;
    if (!CanHear(aSpeech.part, actor->currentProcess != nullptr, actor->GetNiNode() != nullptr))
        return;
    const ScopedSet playback(s_playing, true);
    if (aSpeech.part == SpeechPart::Subtitle)
    {
        ENGINE_FUNCTION(subtitle, 52626);
        if (auto* subtitles = SubtitleManager::Get())
            subtitle(subtitles, actor, aSpeech.text.c_str(), aSpeech.force);
        return;
    }
    actor->StopCurrentDialogue(true);
    if (aSpeech.part == SpeechPart::Voice && actor->currentProcess)
    {
        ENGINE_FUNCTION(speak, 37542);
        std::array<uint32_t, 3> handle{UINT32_MAX};
        speak(actor, aSpeech.text.c_str(), handle.data(), 0, 0x32, 0, 0, 0, 0, false, 0, false, true, true);
    }
}
} // namespace Coop::Native
