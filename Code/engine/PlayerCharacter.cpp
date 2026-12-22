#include <PlayerCharacter.h>




#include <Events.h>


#include <Forms/ActorValueInfo.h>
#include <TES.h>
#include <Camera/PlayerCamera.h>
#include <Forms/SpellItem.h>
#include <Forms/TESObjectWEAP.h>
#include <AI/AIProcess.h>
#include <DefaultObjectManager.h>
#include <EquipManager.h>
#include <Magic/MagicCaster.h>
#include <References.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Interface/UI.h>


#include <atomic>
#include <bit>
#include <utility>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>
#include <Functions/Pairs.h>

PlayerCharacter* PlayerCharacter::Get() noexcept
{
    POINTER_SKYRIMSE(PlayerCharacter*, s_character, 401069);

    return *s_character.Get();
}

const GameArray<TintMask*>& PlayerCharacter::GetTints() const noexcept
{
    if (overlayTints)
        return *overlayTints;

    return baseTints;
}

bool PlayerCharacter::CenterOnCell(const char* acpEditorId, TESObjectCELL* apCell) noexcept
{
    ENGINE_FUNCTION(s_centerOnCell, 40437);
    return s_centerOnCell(this, acpEditorId, apCell);
}

void PlayerCharacter::CountKill(Actor& aVictim) noexcept
{
    POINTER_SKYRIMSE(ActorKillStats, stats, 381142);
    ENGINE_FUNCTION(source, 38338);
    ENGINE_FUNCTION(record, 37011);
    const ActorKillCredit event{this, &aVictim};
    record(stats.Get(), &event, source());
}

void PlayerCharacter::RebuildTintMasks() noexcept
{
    ENGINE_FUNCTION(s_rebuildTintMasks, 40696);
    s_rebuildTintMasks(this);
}

void PlayerCharacter::SetDifficulty(const int32_t aDifficulty, bool /*aForceUpdate*/, bool /*aExpectGameDataLoaded*/) noexcept
{
    if (aDifficulty > 5 || aDifficulty < 0)
        return;

    int32_t* difficultySetting = Settings::GetDifficulty();
    *difficultySetting = difficulty = aDifficulty;
}

void PlayerCharacter::SetAIDriven(bool aDriven) noexcept
{
    ENGINE_FUNCTION(s_setAiDriven, 40586);
    s_setAiDriven.Get()(this, aDriven);
}

