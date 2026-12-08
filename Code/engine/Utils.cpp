#include <Utils.h>
#include <core/SessionIds.h>
#include <Structs/ScriptValue.h>
#include <Actor.h>
#include <VersionDb.h>
#include <Functions/Core.h>

namespace Utils
{

TESForm* GetFormBySessionId(uint32_t aSessionId) noexcept
{
    if (const uint32_t cFormId = GetFormIdBySessionId(aSessionId))
        return TESForm::GetById(cFormId);
    return nullptr;
}

void ShowHudMessage(const std::string& acMessage, bool aCancelIfQueued)
{
    ENGINE_FUNCTION(s_showHudMessage, 52933);
    s_showHudMessage(acMessage.c_str(), nullptr, aCancelIfQueued);
}

} // namespace Utils
