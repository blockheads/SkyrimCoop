#pragma once
#include <cstdint>
#include <optional>

struct ActiveEffect;
struct Actor;
struct BSInputEnableManager;
struct BSString;
struct NiAVObject;
struct PlayerCharacter;
struct TESObjectREFR;

namespace Hooks
{
struct DeathCallbacks
{
    bool (*keepHands)(Actor*);
    bool (*keepMagic)(Actor*, bool aDying, bool aEmptying);
    bool (*spareEffect)(ActiveEffect*, bool aDispelAll);
    void (*killed)(Actor*, Actor*);
    std::optional<float> (*mass)(const NiAVObject*);
    std::optional<bool> (*prompt)(TESObjectREFR*, BSString*);
    bool (*critical)(Actor*, uint32_t);
    bool (*pile)(Actor*);
    void (*shown)(PlayerCharacter*);
    uint32_t (*controls)(uint32_t, bool);
};

void SetDeathCallbacks(const DeathCallbacks& aCallbacks);
// 37896 around the engine's call: the actor it kills is dying until it returns.
void Kill(void (*apReal)(Actor*, Actor*, float, bool, bool), Actor* apActor, Actor* apKiller, float aDamage, bool aFlag,
          bool aImmediate);
void AfterKill(Actor* apActor, Actor* apKiller);
std::optional<bool> PlayerPrompt(TESObjectREFR* apTarget, BSString* apText);
void ToggleDeathControls(BSInputEnableManager* apManager, uint32_t aFlags, bool aEnable);
} // namespace Hooks
