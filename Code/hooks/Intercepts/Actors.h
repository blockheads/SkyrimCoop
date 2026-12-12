#pragma once

struct Actor;

namespace Hooks
{
using SuppressDecision = bool (*)(const Actor*);
using UpdateCopy = bool (*)(Actor*);
using MoveCopy = bool (*)(Actor*, float);
void SetActorCallbacks(SuppressDecision aSuppressDecision, UpdateCopy aUpdate, UpdateCopy aPackage, MoveCopy aMove);
} // namespace Hooks
