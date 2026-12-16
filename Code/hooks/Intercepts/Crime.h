#pragma once
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Interface.h>
#include <Functions/References.h>

struct Skills;
namespace Hooks
{
struct CrimeCallbacks
{
    void (*stealAlarm)(Actor* apActor, TESObjectREFR* apRef, TESForm* apItem, int32_t aCount, int32_t aTotal,
                       TESForm* apOwner, bool aWarn, Engine::SignatureOf<37422>* apReal);
    void (*caughtPicking)(PlayerCharacter* apPlayer, TESObjectREFR* apVictim, TESForm* apItem, int32_t aCount,
                          Engine::SignatureOf<37423>* apReal);
    void (*assault)(Actor* apVictim, Actor* apAttacker, bool aHostile, uint32_t aValue,
                    Engine::SignatureOf<37425>* apReal);
    void (*murder)(Actor* apVictim, Actor* apAttacker, Engine::SignatureOf<37426>* apReal);
    void (*trespass)(Actor* apActor, TESObjectREFR* apRef, TESForm* apOwner, uint32_t aCrime,
                     Engine::SignatureOf<37427>* apReal);
    void (*werewolf)(Actor* apWitness, Actor* apActor, Engine::SignatureOf<37428>* apReal);
    uint32_t (*crimeGold)(Actor* apActor, TESFaction* apFaction, Engine::SignatureOf<37379>* apReal);
    bool (*known)(ProcessLists* apProcesses, TESObjectREFR* apVictim, TESObjectREFR* apCriminal, Actor* apWitness,
                  uint32_t aType, int32_t aUnknown, int32_t aDay, Engine::SignatureOf<41354>* apReal);
    void (*report)(Actor* apActor, CrimeEngine::Crime* apCrime, Engine::SignatureOf<37679>* apReal);
    void* (*knowledge)(void* apProcess, Actor* apWitness, Actor* apTarget, Engine::SignatureOf<39515>* apReal);
    int32_t (*detection)(Actor* apWitness, Actor* apTarget, uint32_t aPriority, Engine::SignatureOf<37764>* apReal);
    void* (*assigned)(AIProcess* apProcess, void* apCrime, Engine::SignatureOf<39557>* apReal);
    void* (*judge)(AIProcess* apProcess, Actor* apWitness, Engine::SignatureOf<39631>* apReal);
    void (*warning)(AIProcess* apProcess, Actor* apActor, Engine::SignatureOf<39673>* apReal);
    void (*fine)(PlayerCharacter* apPlayer, TESFaction* apFaction, bool aTravel, bool aStolen,
                 Engine::SignatureOf<40659>* apReal);
    uintptr_t (*prison)(PlayerCharacter* apPlayer, TESFaction* apFaction, bool aTake, bool aFlag,
                        Engine::SignatureOf<40655>* apReal);
    uintptr_t (*seize)(ExtraContainerChanges::Data* apItems, TESObjectREFR* apFrom, TESObjectREFR* apTo,
                       TESForm* apOwner, bool aAll, bool aShow, Engine::SignatureOf<16120>* apReal);
    uintptr_t (*openLock)(TESObjectREFR* apRef, Engine::SignatureOf<51959>* apReal);
    bool (*lockCrime)(void* apMenu, Engine::SignatureOf<51981>* apReal);
    TESObjectREFR* (*warned)(TESObjectREFR*, bool);
    const NiPoint3* (*turn)(const NiPoint3*);
    bool (*sentence)(int32_t);
    bool (*enemy)(TESFaction*, Engine::SignatureOf<24504>*);
    void (*changed)();
};
void SetCrimeCallbacks(CrimeCallbacks aCalls);
void ServeTime(Skills** apSkills, int32_t aBounty);
} // namespace Hooks
