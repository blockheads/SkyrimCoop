#include <Audio/EmitterGuard.h>

#include <Audio/BSAudioManager.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Primitives.h>
#include <atomic>
#include <cmath>

namespace
{
std::atomic<uint32_t> s_count{0};
std::atomic<uint32_t> s_soundId{0};
std::atomic<uint32_t> s_resourceFile{0};

// BSXAudio2GameSound::SetEmitterPositionImpl (68007, vfunc 0x15), on the audio thread: the sound keeps its last position.
using TSetEmitterPosition = uintptr_t(BSXAudio2GameSound*, const NiPoint3*);
TSetEmitterPosition* RealSetEmitterPosition = nullptr;

uintptr_t HookSetEmitterPosition(BSXAudio2GameSound* apSound, const NiPoint3* apPosition)
{
    if (apPosition && std::isfinite(apPosition->x) && std::isfinite(apPosition->y) && std::isfinite(apPosition->z))
        return RealSetEmitterPosition(apSound, apPosition);
    if (apSound)
    {
        s_soundId.store(apSound->soundId, std::memory_order_relaxed);
        s_resourceFile.store(apSound->resourceFile, std::memory_order_relaxed);
    }
    if (s_count.fetch_add(1, std::memory_order_relaxed) == 0)
        spdlog::warn("A sound's emitter position was not finite (sound {}, file {:08X}): refused, from now on silently",
                     apSound ? apSound->soundId : 0, apSound ? apSound->resourceFile : 0);
    return 0;
}

Hooks::Initializer s_emitterGuardHooks([]() { HOOK_ID(68007, &RealSetEmitterPosition, HookSetEmitterPosition); });
} // namespace

EmitterGuard::Refusal EmitterGuard::Last() noexcept
{
    return {s_count.load(std::memory_order_relaxed), s_soundId.load(std::memory_order_relaxed), s_resourceFile.load(std::memory_order_relaxed)};
}
