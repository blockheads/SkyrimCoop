#pragma once

struct ActorKnowledge : NiRefObject
{
    uint32_t hOwner; // reference handles (CommonLibSSE-NG: ActorHandle)
    uint32_t hTarget;
    int32_t eFactionFightReaction;
};
