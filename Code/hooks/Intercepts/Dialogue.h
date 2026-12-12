#pragma once
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Interface.h>
#include <Functions/Misc.h>

namespace Hooks
{
struct DialogueCallbacks
{
    bool (*countGold)(TESObjectREFR*, TESForm*, double*);
    bool (*activate)(TESObjectREFR*, TESObjectREFR*);
    bool (*otherPlayer)(Actor*);
    bool (*start)(Actor*, bool, TESTopicInfo*, bool&);
    bool (*starting)();
    float (*lookAngle)(PlayerCharacter*, Engine::SignatureOf<40498>*);
    uint64_t (*begin)(TESTopicInfo*, int32_t, uint32_t*, bool, Engine::SignatureOf<25616>*);
    uint64_t (*build)(MenuTopicManager*, Engine::SignatureOf<35287>*);
    void (*topic)(TESTopic*);
    bool (*list)();
    bool (*ready)();
    bool (*close)(MenuTopicManager*, const MenuOpenCloseEvent*);
    bool (*pick)(const FxDelegateArgs*);
    bool (*skip)();
    bool (*voice)(Actor*, const char*);
    bool (*subtitle)(TESObjectREFR*, const char*, bool&);
    bool (*update)(Actor*);
    void (*look)(AIProcess*, TESObjectREFR*, Engine::SignatureOf<39465>*);
    bool (*rotate)(Actor*, Engine::SignatureOf<38011>*);
};

void SetDialogueCallbacks(const DialogueCallbacks* apCallbacks);

} // namespace Hooks
