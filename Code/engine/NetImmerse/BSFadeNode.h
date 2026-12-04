#pragma once

#include <NetImmerse/NiNode.h>

// CommonLibSSE-NG BSFadeNode, SE/AE layout: a model's root (an actor's 3D).
struct BSFadeNode : NiNode
{
    float unk128;
    float unk12C;
    // The opacity the renderer reached (BSFadeNode::UpdateFade 105486; actor-state.md, "Actor alpha").
    float currentFade; // 130
};
static_assert(sizeof(NiNode) == 0x128);
static_assert(offsetof(BSFadeNode, currentFade) == 0x130);
