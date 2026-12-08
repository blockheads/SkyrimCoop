#include <FormState.h>

#include <Forms/TESForm.h>
#include <items/Overrides.h>
#include <SaveLoad.h>
#include <Functions/SaveLoad.h>

namespace FormState
{
namespace
{
// Set on a form while its changes load (35569), cleared after FinishLoadGame (35567).
constexpr uint32_t cLoadingFlag = 0x200000;
constexpr uint32_t cDeletedFlag = 0x20;
} // namespace

bool Save(const TESForm& acForm, uint32_t aChangeFlags, std::string& aData) noexcept
{
    const BGSSaveLoadGame* pSaveLoad = BGSSaveLoadGame::Get();
    if (!pSaveLoad || pSaveLoad->IsSavingOrLoading())
        return false;

    const ScopedSaveLoadOverride networkIds;
    BGSSaveFormBuffer buffer;
    buffer.SetHeader(acForm.formID, aChangeFlags, static_cast<uint8_t>(acForm.formType), BGSSaveLoadGame::CurrentVersion());
    buffer.form = const_cast<TESForm*>(&acForm);
    acForm.Save(&buffer);
    aData.assign(buffer.buffer ? buffer.buffer : "", buffer.position);
    return true;
}

bool Load(TESForm& aForm, uint32_t aChangeFlags, const std::string& acData) noexcept
{
    BGSSaveLoadGame* pSaveLoad = BGSSaveLoadGame::Get();
    if (!pSaveLoad || pSaveLoad->IsSavingOrLoading())
        return false;

    const ScopedSaveLoadOverride networkIds;
    BGSLoadFormBuffer buffer;
    buffer.SetData(acData.data(), static_cast<uint32_t>(acData.size()));
    buffer.formId = aForm.formID;
    buffer.form = &aForm;
    buffer.changeFlags = aChangeFlags;
    buffer.version = BGSSaveLoadGame::CurrentVersion();

    const bool cWasClear = pSaveLoad->BeginLoading();
    aForm.formFlags |= cLoadingFlag;
    aForm.Load(&buffer);
    // The engine's InitLoadGame and FinishLoadGame pass reads only the header (35567).
    buffer.SetData(nullptr, 0);
    aForm.InitLoadGame(&buffer);
    if ((aForm.formFlags & cDeletedFlag) == 0)
        aForm.FinishLoadGame(&buffer);
    aForm.formFlags &= ~cLoadingFlag;
    pSaveLoad->EndLoading(cWasClear);
    return true;
}

bool SaveGlobal(uint32_t aType, std::string& aData) noexcept
{
    const BGSSaveLoadGame* pSaveLoad = BGSSaveLoadGame::Get();
    if (!pSaveLoad || pSaveLoad->IsSavingOrLoading())
        return false;
    ENGINE_FUNCTION(s_saveGlobal, 35639);
    const ScopedSaveLoadOverride networkIds;
    BGSSaveFormBuffer buffer;
    if (!s_saveGlobal(aType, &buffer))
        return false;
    aData.assign(buffer.buffer ? buffer.buffer : "", buffer.position);
    return true;
}

bool LoadGlobal(uint32_t aType, const std::string& acData) noexcept
{
    BGSSaveLoadGame* pSaveLoad = BGSSaveLoadGame::Get();
    if (!pSaveLoad || pSaveLoad->IsSavingOrLoading())
        return false;
    ENGINE_FUNCTION(s_loadGlobal, 35642);
    const ScopedSaveLoadOverride networkIds;
    BGSLoadFormBuffer buffer;
    buffer.SetData(acData.data(), static_cast<uint32_t>(acData.size()));
    buffer.version = BGSSaveLoadGame::CurrentVersion();
    const bool cWasClear = pSaveLoad->BeginLoading();
    const bool cLoaded = s_loadGlobal(aType, &buffer);
    buffer.SetData(nullptr, 0);
    pSaveLoad->EndLoading(cWasClear);
    return cLoaded;
}
} // namespace FormState
