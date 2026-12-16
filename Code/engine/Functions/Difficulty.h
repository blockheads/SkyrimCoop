#pragma once
#include <EngineFunction.h>

struct INISettingCollection;
struct Setting;

// INISettingCollection::WriteSetting, also used for SkyrimPrefs.ini (docs/re/systems/difficulty.md).
ENGINE_SIGNATURE(75940, bool(INISettingCollection*, Setting*));
