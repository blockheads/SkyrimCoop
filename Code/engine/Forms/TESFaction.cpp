#include <Forms/TESFaction.h>
#include <VersionDb.h>
#include <Functions/Forms.h>

void TESFaction::SetPlayerEnemy(bool aEnemy) noexcept
{
    ENGINE_FUNCTION(s_setPlayerEnemy, 24505);
    s_setPlayerEnemy(this, aEnemy);
}
