#pragma once
#include <Functions/Core.h>

namespace Hooks
{
struct FrameGuards
{
    void (*emitter)(BSXAudio2GameSound*, const NiPoint3*, Engine::SignatureOf<68007>*);
    void (*step)(float);
    void (*beforeDraw)();
};

void SetFrameGuards(FrameGuards aCallbacks);
} // namespace Hooks
