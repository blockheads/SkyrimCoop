// A sound's emitter never takes a non-finite position: one NaN silences the whole mix for good
// (docs/re/systems/audio.md, The full mute).
#include <Audio/BSXAudio2GameSound.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Primitives.h>
#include <atomic>
#include <cmath>

namespace
{
// BSXAudio2GameSound::SetEmitterPositionImpl (68007, vfunc 0x0F): 67707 passes the followed node's live translation.
using TSetEmitterPosition = void(BSXAudio2GameSound*, const NiPoint3*);
TSetEmitterPosition* RealSetEmitterPosition = nullptr;
std::atomic<bool> s_warned{false};

void HookSetEmitterPosition(BSXAudio2GameSound* apSound, const NiPoint3* apPosition)
{
    if (!apPosition)
        return RealSetEmitterPosition(apSound, apPosition);
    // Read once: a pose job can write the node between a check and the engine's own read.
    const NiPoint3 cPosition = *apPosition;
    if (std::isfinite(cPosition.x) && std::isfinite(cPosition.y) && std::isfinite(cPosition.z))
        return RealSetEmitterPosition(apSound, &cPosition);
    if (!s_warned.exchange(true, std::memory_order_relaxed))
        spdlog::warn("A sound's emitter position was not finite (sound {}, file {:08X}): refused, from now on silently",
                     apSound ? apSound->soundId : 0, apSound ? apSound->resourceFile : 0);
}

Hooks::Initializer s_emitterGuardHooks([]() { HOOK_ID(68007, &RealSetEmitterPosition, HookSetEmitterPosition); });
} // namespace
