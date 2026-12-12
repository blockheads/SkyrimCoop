#pragma once

#include <cstdint>
struct Actor;
struct TESObjectREFR;

namespace Hooks
{
using SuppressDecision = bool (*)(const Actor*);
using UpdateCopy = bool (*)(Actor*);
using MoveCopy = bool (*)(Actor*, float);
struct ActorCallbacks
{
    uint16_t (*level)(const Actor*);
    SuppressDecision combat;
    SuppressDecision damage;
    UpdateCopy update;
    UpdateCopy package;
    MoveCopy move;
    bool (*refuseModel)(TESObjectREFR*);
    void (*loaded)(uint32_t);
};
void SetActorCallbacks(ActorCallbacks aCallbacks);
} // namespace Hooks
