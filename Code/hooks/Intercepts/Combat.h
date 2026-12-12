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
    Actor* (*eligibility)(Actor*, Actor*);
    bool (*damage)(Actor*, float, Actor*, bool, Engine::SignatureOf<37335>*);
    void (*deal)(Actor*, Actor*, void*, bool, Engine::SignatureOf<38627>*);
    bool (*stagger)(Actor*, float, Actor*);
    bool (*killed)(const ActorKillCredit*);
    void (*health)(Actor*, Actor*, float);
    bool (*ignoreAttack)(Actor*, Actor*);
    bool (*ignoreSkill)();
    void (*skillUsed)(int32_t, float);
    void* (*swing)(void*, Engine::SignatureOf<38628>*);
    bool (*together)(Actor*, TESObjectREFR*);
    bool (*sweep)(void*);
    void (*impact)(Projectile*, void*);
    void (*stop)(Actor*, Engine::SignatureOf<38566>*);
    bool (*copy)(Actor*);
    bool (*held)(CombatGroup*);
    bool (*update)(Actor*);
    void (*select)(CombatTargetSelectorStandard*, uint32_t*);
    bool (*hostile)(Actor*, Actor*);
    int32_t (*reaction)(Actor*, Actor*, bool, Engine::SignatureOf<37667>*);
    bool (*attack)(Actor*, Actor*, int32_t, uint8_t, Engine::SignatureOf<37534>*);
};
void SetCombatCallbacks(CombatCallbacks aCallbacks);
#if COOP_TEST_HARNESS
using SwingObserver = void (*)(const void*, const float*, const float*, float, bool);
void SetSwingObserver(SwingObserver aObserve);
#endif
uint64_t ProcessHit(TESObjectREFR* apTarget, HitData* apHit, Engine::SignatureOf<38586>* apReal);

} // namespace Hooks
