#include <Crime.h>
#include <Forms/ActorValueInfo.h>
#include <PlayerCharacter.h>
#include <Misc/ActorKnowledge.h>
#include <adapters/Actors/Reference.h>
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
    const auto target = view->players.find(to);
    if (target == view->players.end())
        return;
    if (!view->guest && to != view->here)
        target->second->dirty.store(true, std::memory_order_relaxed);
    const bool hide = StealthCallbacks::HidePass(view->actors->copies.contains(from), view->players.contains(from),
                                                 true, to == view->here);
    const DetectionPass seen{apState->Level, apState->LineOfSight, apState->Seen, apState->Unk16};
    const auto pass = StealthCallbacks::Pass(hide, seen);
    if (pass == seen)
        return;
    apState->Level = pass.level;
    apState->LineOfSight = pass.lineOfSight;
    apState->Seen = pass.seen;
    apState->Unk16 = pass.flags;
}

bool Senses::Player(TESObjectREFR* apActor, bool aNative) const
{
    if (aNative || !apActor || apActor->formType != Actor::Type || !apActor->IsTemporary())
        return StealthCallbacks::AsPlayer(aNative, CombatSide::World);
    const auto view = Active();
    const auto* row = view ? view->actors->Find(static_cast<Actor*>(apActor)) : nullptr;
    return StealthCallbacks::AsPlayer(aNative, row ? row->side : CombatSide::World);
}

bool Senses::Noise(TESObjectREFR* apActor) const
{
    return StealthCallbacks::AcceptNoise(Player(apActor));
}

bool Senses::Highest(Actor* apActor, int32_t& aLevel, uint32_t& aSeeing) const
{
    const auto view = Active();
    const auto meter = view ? StealthCallbacks::Meter(view->guest, apActor == PlayerCharacter::Get(), view->eye)
                            : std::nullopt;
    if (!meter)
        return false;
    aLevel = meter->level;
    aSeeing = meter->seeing;
    return true;
}

bool Senses::Lowest(Actor* apActor, float& aStealth) const
{
    const auto view = Active();
    const auto meter = view ? StealthCallbacks::Meter(view->guest, apActor == PlayerCharacter::Get(), view->eye)
                            : std::nullopt;
    if (!meter)
        return false;
    aStealth = meter->stealth;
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
    // A process can be replaced without a new actor life. Never give its next occupant the old light.
    const auto target = view->actors->Resolve(found->second);
    if (!target.Get() || target.Get()->currentProcess != apProcess)
        return false;
    const auto exposure = view->exposure.find(found->second.actor);
    if (exposure == view->exposure.end() || exposure->second.body != found->second)
        return false;
    aLight = static_cast<float>(exposure->second.light);
    return true;
}

bool Senses::Skill(ActorValueOwner* apOwner, float& aSkill) const
{
    const auto view = Active();
    if (!view || !view->trained.contains(apOwner))
        return false;
    // 26365 rescales only the local player. Read 27284 on this copy after training and before entry point 57.
    ENGINE_FUNCTION(clamped, 27284);
    POINTER_SKYRIMSE(float, offset, 371398);
    POINTER_SKYRIMSE(float, multiplier, 371401);
    aSkill = StealthCallbacks::Sneak({*offset.Get(), *multiplier.Get()}, clamped(apOwner, ActorValueInfo::kSneak));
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
    if (!view || StealthCallbacks::Strike(apStriker == PlayerCharacter::Get(), !victim || !victim->Player(), view->guest) !=
                     StrikeCheck::HostReading)
        return false;
    aLevel = StealthCallbacks::StrikeLevel(view->eye ? &*view->eye : nullptr, victim ? victim->life : ActorLife{});
    return true;
}
} // namespace Coop::Native
