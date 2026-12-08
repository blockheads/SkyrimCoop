#pragma once

#include <NoCopyMove.h>

#include <string>
#include <cstdint>

#include <core/ActorProof.h>

// What an actor says. One part of IActorBridge (ports/IActorBridge.h).
struct IActorSpeech
{
    virtual ~IActorSpeech() = default;
    IActorSpeech() = default;
    NO_COPY_MOVE(IActorSpeech);

    virtual void ActorSpeakSound(const CopyActor& acCopy, const std::string& acFilename) noexcept = 0;
    virtual void ActorStopCurrentDialogue(const CopyActor& acCopy) noexcept = 0;
    // The owner's subtitle over the copy (aTopicInfoFormId 0 if this game lacks it); aForce: at any distance.
    virtual void ActorShowSubtitle(const CopyActor& acCopy, const std::string& acText, uint32_t aTopicInfoFormId, bool aForce) noexcept = 0;
};
