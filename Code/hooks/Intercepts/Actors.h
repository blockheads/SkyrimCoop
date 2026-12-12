#pragma once

struct Actor;

namespace Hooks
{
using SuppressDecision = bool (*)(const Actor*);
using UpdateCopy = bool (*)(Actor*);
using MoveCopy = bool (*)(Actor*, float);
struct ActorCallbacks
{
    SuppressDecision combat;
    SuppressDecision damage;
    UpdateCopy update;
    UpdateCopy package;
    MoveCopy move;
};
void SetActorCallbacks(ActorCallbacks aCallbacks);
} // namespace Hooks
