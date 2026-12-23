#pragma once
#include <Functions/Core.h>
#include <Functions/References.h>

namespace Hooks
{
struct FrameGuards
{
    void (*emitter)(BSXAudio2GameSound*, const NiPoint3*, Engine::SignatureOf<68007>*);
    void (*step)();
    void (*beforeDraw)();
    void (*idles)(TESObjectREFR*, Engine::SignatureOf<20122>*);
};

void SetFrameGuards(FrameGuards aCallbacks);
} // namespace Hooks
