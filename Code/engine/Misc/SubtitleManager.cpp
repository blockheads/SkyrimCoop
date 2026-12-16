#include "Misc/SubtitleManager.h"


#include <TESObjectREFR.h>
#include <Actor.h>

#include <Forms/TESTopicInfo.h>
#include <Misc/BSFixedString.h>
#include <RTTI.h>
#include <VersionDb.h>
#include <Functions/Misc.h>

SubtitleManager* SubtitleManager::Get() noexcept
{
    POINTER_SKYRIMSE(SubtitleManager*, s_singleton, 400443);
    return *s_singleton.Get();
}
