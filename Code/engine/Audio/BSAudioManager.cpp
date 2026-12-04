#include <Audio/BSAudioManager.h>

BSAudioManager* BSAudioManager::Get() noexcept
{
    using TGetSingleton = BSAudioManager*();
    POINTER_SKYRIMSE(TGetSingleton, s_get, 67652);
    return s_get.Get()();
}

BSXAudio2Audio* BSAudioManager::Platform() noexcept
{
    using TQPlatform = BSXAudio2Audio*();
    POINTER_SKYRIMSE(TQPlatform, s_platform, 67653);
    return s_platform.Get()();
}

uint32_t BSAudioManager::SoundCount() noexcept
{
    POINTER_SKYRIMSE(uint32_t, s_count, 410147);
    return *s_count.Get();
}

int32_t BSAudioManager::LoadTaskCount() noexcept
{
    POINTER_SKYRIMSE(int32_t, s_count, 410105);
    return *s_count.Get();
}

void* BSAudioManager::ReverbSubmixVoice() noexcept
{
    POINTER_SKYRIMSE(void*, s_voice, 410140);
    return *s_voice.Get();
}

X3DAudioListener* BSAudioManager::Listener() noexcept
{
    POINTER_SKYRIMSE(X3DAudioListener*, s_listener, 410150);
    return *s_listener.Get();
}

uint32_t BSAudioManager::ReverbTransitionStartTick() noexcept
{
    POINTER_SKYRIMSE(uint32_t, s_tick, 410142);
    return *s_tick.Get();
}

uint32_t BSAudioManager::ReverbTransitionEndTick() noexcept
{
    POINTER_SKYRIMSE(uint32_t, s_tick, 410141);
    return *s_tick.Get();
}

bool BSAudioManager::GetSoundHandle(BSSoundHandle& aHandle, void* apDescriptor, uint32_t aFlags) noexcept
{
    using TGetSoundHandle = bool(BSAudioManager*, BSSoundHandle&, void*, uint32_t);
    POINTER_SKYRIMSE(TGetSoundHandle, s_get, 67666);
    return s_get.Get()(this, aHandle, apDescriptor, aFlags);
}

bool BSSoundHandle::Play() noexcept
{
    using TPlay = bool(BSSoundHandle*);
    POINTER_SKYRIMSE(TPlay, s_play, 67616);
    return s_play.Get()(this);
}

bool BSSoundHandle::Stop() noexcept
{
    using TStop = bool(BSSoundHandle*);
    POINTER_SKYRIMSE(TStop, s_stop, 67619);
    return s_stop.Get()(this);
}

bool BSSoundHandle::SetPosition(float aX, float aY, float aZ) noexcept
{
    using TSetPosition = bool(BSSoundHandle*, float, float, float);
    POINTER_SKYRIMSE(TSetPosition, s_set, 67631);
    return s_set.Get()(this, aX, aY, aZ);
}
