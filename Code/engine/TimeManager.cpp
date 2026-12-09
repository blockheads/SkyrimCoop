#include <TimeManager.h>
#include <VersionDb.h>
#include <PlayerCharacter.h>
#include <TESObjectREFR.h>

#include <utility>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>

TimeData* TimeData::Get() noexcept
{
    POINTER_SKYRIMSE(TimeData*, s_instance, 400447);
    return *s_instance.Get();
}
