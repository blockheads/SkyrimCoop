#include <Components/TESAIForm.h>

#include <VersionDb.h>
#include <Functions/Forms.h>

uint8_t TESAIForm::GetConfidence() const noexcept
{
    ENGINE_FUNCTION(s_getConfidence, 14457);
    return s_getConfidence(this);
}
