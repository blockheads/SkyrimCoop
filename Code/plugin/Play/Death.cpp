#include <Intercepts/Death.h>
#include <Play/Death.h>
#include <PlayerCharacter.h>
#include <adapters/Death/PlayerDeath.h>
#include <death/DeathControls.h>
#include <death/rules/CriticalStage.h>
#include <death/rules/Equipment.h>
#include <death/rules/Life.h>
#include <game/GameInput.h>

namespace Coop::Runtime
{
namespace
{
Native::PlayerDeath* s_native{};
std::shared_ptr<GameInput> (*s_input)(){};

// Each callback pins its original world's state. Nothing queued here can read a subsequent Game.
std::shared_ptr<DeathControls> Controls()
{
    const auto input = s_input ? s_input() : nullptr;
    return input && input->CanAct() ? input->death.load() : nullptr;
}

bool SpareEffect(ActiveEffect* apEffect, bool aDispelAll)
{
    const auto* returning = aDispelAll ? Native::PlayerDeath::Reviving() : nullptr;
    if (aDispelAll && !returning)
        return false;
    const auto* caster = Native::PlayerDeath::SummonCaster(apEffect);
    return caster && Controls() && KeepSummon(s_native->Player(caster), aDispelAll, caster == returning);
}

void Killed(Actor* apActor, Actor* apKiller)
{
    const auto controls = Controls();
    if (!controls || !apActor || !ExcludeHeldBodies(s_native->Player(apActor), apActor->IsDead()))
        return;
    if (apActor == PlayerCharacter::Get())
        controls->Killed(s_native->Killer(apKiller));
    Native::PlayerDeath::DisableHeldCollision(*apActor);
}

PlayerUse Use(TESObjectREFR* apTarget)
{
    const auto* copy = Controls() ? s_native->Copy(apTarget) : nullptr;
    return DecidePlayerUse(copy != nullptr, copy && copy->IsDead());
}

std::optional<bool> Prompt(TESObjectREFR* apTarget, BSString* apText)
{
    switch (Use(apTarget))
    {
    case PlayerUse::None:
        return false;
    case PlayerUse::Drag:
        return Native::PlayerDeath::DragText(apText);
    case PlayerUse::Native:
        return {};
    }
    return {};
}

bool Critical(Actor* apActor, uint32_t aStage)
{
    const auto controls = Controls();
    return controls && controls->BlockStage(s_native->Player(apActor), apActor == PlayerCharacter::Get(), aStage);
}
} // namespace

bool PressPlayer(TESObjectREFR* apTarget, TESObjectREFR* apUser)
{
    return apUser && apUser == PlayerCharacter::Get() && Use(apTarget) != PlayerUse::Native;
}

void ConnectDeath(Native::PlayerDeath& aDeath, std::shared_ptr<GameInput> (*aInput)())
{
    s_native = &aDeath;
    s_input = aInput;
    Hooks::SetDeathCallbacks({
        .keepHands = [](Actor* apActor) { return KeepHands(s_native->Player(apActor), bool(Controls())); },
        .keepMagic =
            [](Actor* apActor, bool aDying, bool aEmptying) {
                // Ordinary spell changes stop here, before the session is looked up.
                return aDying && KeepMagic(KeepHands(s_native->Player(apActor), bool(Controls())), aDying, aEmptying);
            },
        .spareEffect = &SpareEffect,
        .killed = &Killed,
        .mass = [](const NiAVObject* apRoot) { return Controls() ? s_native->BodyWeight(apRoot) : std::nullopt; },
        .prompt = &Prompt,
        .critical = &Critical,
        .pile = [](Actor* apActor) { return Controls() && !CriticalStage::TakesAshPile(s_native->Player(apActor)); },
        .shown =
            [](PlayerCharacter* apPlayer) {
                if (const auto controls = Controls(); controls && controls->Ash())
                    Native::PlayerDeath::OnShow(apPlayer);
            },
        .controls =
            [](uint32_t aFlags, bool aEnable) {
                const auto controls = Controls();
                return controls ? controls->Filter(aFlags, aEnable) : aFlags;
            },
    });
}
} // namespace Coop::Runtime
