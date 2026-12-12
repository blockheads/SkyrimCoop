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
    bool (*activate)(TESObjectREFR*, TESObjectREFR*);
    bool (*otherPlayer)(Actor*);
    bool (*start)(Actor*, bool, TESTopicInfo*, bool&);
    bool (*starting)();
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

template <auto& aPort> void BindDialogue()
{
    static constexpr DialogueCallbacks callbacks{
        .activate = [](auto... args) { return aPort.Activate(args...); },
        .otherPlayer = [](Actor* apActor) { return aPort.OtherPlayer(apActor); },
        .start = [](Actor* apActor, bool aForced, TESTopicInfo* apInfo, bool& aQueued) {
            return aPort.Asked(apActor, aForced, apInfo, aQueued);
        },
        .starting = [] { return aPort.Starting(); },
        .begin = [](auto... args) { return aPort.Begin(args...); },
        .build = [](auto... args) { return aPort.Build(args...); },
        .topic = [](TESTopic* apTopic) { aPort.Topic(apTopic); },
        .list = [] { return aPort.HoldList(); },
        .ready = [] { return aPort.HoldReady(); },
        .close = [](auto... args) { return aPort.Closed(args...); },
        .pick = [](const FxDelegateArgs* apArgs) { return aPort.Pick(apArgs); },
        .skip = [] { return aPort.SkipPressed(); },
        .voice = [](auto... args) { return aPort.Voice(args...); },
        .subtitle = [](TESObjectREFR* apActor, const char* apText, bool& aForce) {
            return aPort.Subtitle(apActor, apText, aForce);
        },
        .update = [](Actor* apActor) { return aPort.SuppressUpdate(apActor); },
        .look = [](auto... args) { aPort.Look(args...); },
        .rotate = [](auto... args) { return aPort.Rotate(args...); },
    };
    SetDialogueCallbacks(&callbacks);
}
} // namespace Hooks
