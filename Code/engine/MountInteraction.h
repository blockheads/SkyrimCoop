#pragma once
#include <Primitives.h>
#include <RefrInteraction.h>

struct BSAnimationGraphChannel;

// 40358 supplies this exact channel list to 63365. 40354 uses it again at detach.
struct MountInteraction : RefrInteraction
{
    bool seated;
    uint8_t pad19[7];
    GameArray<BSAnimationGraphChannel*> channels;
};
static_assert(offsetof(MountInteraction, seated) == 0x18);
static_assert(offsetof(MountInteraction, channels) == 0x20);
static_assert(sizeof(MountInteraction) == 0x38);
