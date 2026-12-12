#pragma once
#include <Functions/Core.h>

namespace Hooks
{
struct FrameGuards
{
    void (*emitter)(BSXAudio2GameSound*, const NiPoint3*, Engine::SignatureOf<68007>*);
    void (*step)(float, bool, Engine::SignatureOf<77850>*);
    void (*graph)(ShadowSceneNode*, void*, Engine::SignatureOf<106385>*);
};

void SetFrameGuards(FrameGuards aCallbacks);
} // namespace Hooks
