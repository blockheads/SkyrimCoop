#pragma once
#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <Functions/Pairs.h>
#include <Functions/References.h>

namespace Hooks
{
struct CombatCallbacks
{
    uint64_t (*process)(TESObjectREFR*, HitData*, Engine::SignatureOf<38586>*);
    bool (*damage)(Actor*, float, Actor*, bool, Engine::SignatureOf<37335>*);
    void (*deal)(Actor*, Actor*, void*, bool, Engine::SignatureOf<38627>*);
    bool (*stagger)(Actor*, float, Actor*);
    void (*killed)(const ActorKillCredit*);
    void (*health)(Actor*, Actor*, float);
    bool (*ignoreAttack)(Actor*, Actor*);
    bool (*ignoreSkill)();
    void* (*swing)(void*, Engine::SignatureOf<38628>*);
    bool (*together)(Actor*, TESObjectREFR*);
    bool (*sweep)(void*);
    void (*impact)(Projectile*, void*);
    bool (*copy)(Actor*);
    bool (*held)(CombatGroup*);
    bool (*update)(Actor*);
    void (*select)(CombatTargetSelectorStandard*, uint32_t*);
    bool (*hostile)(Actor*, Actor*);
    bool (*attack)(Actor*, Actor*, int32_t, uint8_t, Engine::SignatureOf<37534>*);
};
void SetCombatCallbacks(CombatCallbacks aCallbacks);
uint64_t ProcessHit(TESObjectREFR* apTarget, HitData* apHit, Engine::SignatureOf<38586>* apReal);

template <auto& aPort> void BindCombat()
{
    SetCombatCallbacks({
        .process = [](auto... args) { return aPort.Process(args...); },
        .damage = [](auto... args) { return aPort.Damage(args...); },
        .deal = [](auto... args) { aPort.Deal(args...); },
        .stagger = [](auto... args) { return aPort.Stagger(args...); },
        .killed = [](auto... args) { aPort.Killed(args...); },
        .health = [](auto... args) { aPort.Health(args...); },
        .ignoreAttack = [](auto... args) { return aPort.IgnoreAttack(args...); },
        .ignoreSkill = [] { return aPort.IgnoreSkill(); },
        .swing = [](auto... args) { return aPort.Swing(args...); },
        .together = [](auto... args) { return aPort.Together(args...); },
        .sweep = [](auto... args) { return aPort.Sweep(args...); },
        .impact = [](auto... args) { aPort.Impact(args...); },
        .copy = [](auto... args) { return aPort.Copy(args...); },
        .held = [](auto... args) { return aPort.Held(args...); },
        .update = [](auto... args) { return aPort.Update(args...); },
        .select = [](auto... args) { aPort.Select(args...); },
        .hostile = [](auto... args) { return aPort.Hostile(args...); },
        .attack = [](auto... args) { return aPort.Attack(args...); },
    });
}
} // namespace Hooks
