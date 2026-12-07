#pragma once

#include <Structs/ActionEvent.h>
#include <core/ActorProof.h>
#include <string>
#include <cstdint>

// An actor's graph: its variables, state and last action. One part of IActorBridge (ports/IActorBridge.h).
struct IActorAnimation
{
    virtual ~IActorAnimation() = default;

    // Whether the actor's animation graph can play actions (a copy's replay waits for this).
    virtual bool IsAnimationGraphReady(uint32_t aFormId) const noexcept = 0;
    // The actor's behaviour graph state as a savegame keeps it, and loading it into a copy.
    virtual std::string SaveActorGraphState(uint32_t aFormId) const noexcept = 0;
    virtual bool LoadActorGraphState(const CopyActor& acCopy, const std::string& acState) noexcept = 0;
    virtual ActionEvent GetActorLatestAnimation(uint32_t aFormId) const noexcept = 0;
};
