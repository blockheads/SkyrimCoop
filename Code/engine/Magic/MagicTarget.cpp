#include "Magic/MagicTarget.h"

#include <Actor.h>
#include "Magic/EffectItem.h"



#include <PlayerCharacter.h>

#include <Effects/ActiveEffect.h>
#include <TESObjectREFR.h>
#include <Projectiles/Projectile.h>
#include <Utils.h>
#include <Forms/EffectSetting.h>
#include <RTTI.h>
#include <VersionDb.h>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>

Actor* MagicTarget::GetTargetAsActor()
{
    ENGINE_FUNCTION(getTargetAsActor, 34529);
    return getTargetAsActor(this);
}
