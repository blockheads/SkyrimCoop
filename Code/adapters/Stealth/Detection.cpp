#include <Crime.h>
#include <PlayerCharacter.h>
#include <Misc/ActorKnowledge.h>
#include <adapters/Stealth/Senses.h>

namespace Coop::Native
{
void Senses::Pass(ActorKnowledge* apKnowledge, CrimeEngine::DetectionState* apState) const
{
    const auto view = Active();
    if (!view || !apKnowledge || !apState)
        return;
    const auto from = apKnowledge->hOwner;
    const auto to = apKnowledge->hTarget;
    if (!view->guest && to != view->here && view->players.contains(to))
        m_dirty.store(true, std::memory_order_relaxed);
    if (StealthCallbacks::HidePass(view->actors->copies.contains(from), view->players.contains(from),
                                   view->players.contains(to), to == view->here))
    {
        apState->Level = EyeReading::kUnseen;
        apState->LineOfSight = false;
        apState->Seen = false;
        apState->Unk16 = 0;
    }
}

bool Senses::Player(TESObjectREFR* apActor) const
{
    if (!apActor || apActor->formType != Actor::Type || !apActor->IsTemporary())
        return false;
    const auto view = Active();
    const auto* row = view ? view->actors->Find(static_cast<Actor*>(apActor)) : nullptr;
    return row && row->side == CombatSide::OtherPlayer;
}

bool Senses::Noise(Actor* apActor) const
{
    return StealthCallbacks::AcceptNoise(Player(apActor));
}

bool Senses::Highest(Actor* apActor, int32_t& aLevel, uint32_t& aSeeing) const
{
    const auto view = Active();
    if (!view || !view->guest || apActor != PlayerCharacter::Get())
        return false;
    aLevel = view->eye ? view->eye->Level : EyeReading::kUnseen;
    aSeeing = view->eye ? view->eye->Seeing : 0;
    return true;
}

bool Senses::Lowest(Actor* apActor, float& aStealth) const
{
    const auto view = Active();
    if (!view || !view->guest || apActor != PlayerCharacter::Get())
        return false;
    aStealth = view->eye ? view->eye->Stealth : 100.f;
    return true;
}

bool Senses::Light(void* apProcess, float& aLight) const
{
    const auto view = Active();
    if (!view)
        return false;
    const auto found = view->light.find(apProcess);
    if (found == view->light.end())
        return false;
    aLight = found->second;
    return true;
}

bool Senses::Skill(ActorValueOwner* apOwner, float& aSkill) const
{
    const auto view = Active();
    if (!view)
        return false;
    const auto found = view->skill.find(apOwner);
    if (found == view->skill.end())
        return false;
    aSkill = found->second;
    return true;
}

bool Senses::Combat(Actor* apVictim, Actor* apStriker, bool& aValue) const
{
    const auto view = Active();
    const auto* victim = view ? view->actors->Find(apVictim) : nullptr;
    if (!victim || StealthCallbacks::Strike(apStriker == PlayerCharacter::Get(), !victim->Player(), view->guest) ==
                       StrikeCheck::Vanilla)
        return false;
    // Make 44016 reach its final detection question even in a combat group.
    aValue = false;
    return true;
}

bool Senses::DetectionLevel(Actor* apVictim, Actor* apStriker, int32_t& aLevel) const
{
    const auto view = Active();
    const auto* victim = view ? view->actors->Find(apVictim) : nullptr;
    if (!victim || StealthCallbacks::Strike(apStriker == PlayerCharacter::Get(), !victim->Player(), view->guest) !=
                       StrikeCheck::HostReading)
        return false;
    aLevel = view->eye ? StealthCallbacks::StrikeLevel(*view->eye, victim->life) : 1;
    return true;
}
} // namespace Coop::Native
