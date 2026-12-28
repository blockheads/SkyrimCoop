#include <SaveLoad.h>

#include <Forms/TESForm.h>
#include <Main.h>


#include <Functions/SaveLoad.h>

// NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init): the engine's constructor fills it
BGSSaveFormBuffer::BGSSaveFormBuffer() noexcept
{
    ENGINE_FUNCTION(s_ctor, 36035);
    s_ctor(this);
}

BGSSaveFormBuffer::~BGSSaveFormBuffer() noexcept
{
    ENGINE_FUNCTION(s_dtor, 36044);
    s_dtor(this);
}

void BGSSaveFormBuffer::SetHeader(uint32_t aFormId, uint32_t aChangeFlags, uint8_t aFormType, uint8_t aVersion) noexcept
{
    ENGINE_FUNCTION(s_setHeader, 36037);
    s_setHeader(this, aFormId, aChangeFlags, aFormType, aVersion);
}

void BGSSaveFormBuffer::Reserve(uint32_t aSize) noexcept
{
    ENGINE_FUNCTION(s_reserve, 36056);
    s_reserve(this, aSize);
}

// NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init): the engine's constructor fills it
BGSLoadFormBuffer::BGSLoadFormBuffer() noexcept
{
    ENGINE_FUNCTION(s_ctor, 35993);          // BGSLoadGameBuffer's
    ENGINE_FUNCTION(s_dataCtor, 35984); // BGSLoadFormData's
    POINTER_SKYRIMSE(uint8_t, s_vtable, 187480);      // BGSLoadFormBuffer's
    std::memset(this, 0, sizeof(*this));
    s_ctor(this);
    s_dataCtor(&formId);
    vtable = s_vtable.Get();
    unk1C = -1;
}

void BGSLoadFormBuffer::SetData(const char* apData, uint32_t aSize) noexcept
{
    buffer = apData;
    capacity = size = dataSize = aSize;
    position = 0;
}

BGSSaveLoadGame* BGSSaveLoadGame::Get() noexcept
{
    POINTER_SKYRIMSE(BGSSaveLoadGame*, s_singleton, 403330);
    return *s_singleton.Get();
}

uint8_t BGSSaveLoadGame::CurrentVersion() noexcept
{
    ENGINE_FUNCTION(s_currentVersion, 35740);
    return s_currentVersion.Get()(nullptr);
}

bool BGSSaveLoadGame::DropsRollChange() noexcept
{
    const auto* save = Get();
    const auto* main = Main::Get();
    if (!save || !main || !main->onIdle)
        return true;
    return (save->globalFlags & kGlobalAllowChanges) != 0 ||
           ((save->globalFlags & kSaveGameLoading) != 0 && (save->globalFlags & kPositioningPlayer) == 0);
}

bool BGSSaveLoadGame::HasChange(const TESForm& acForm, uint32_t aFlags) const noexcept
{
    ENGINE_FUNCTION(s_getChange, 35577);
    return s_getChange(this, &acForm, aFlags);
}

bool BGSSaveLoadGame::IsFormIdInUse(uint32_t aFormId) const noexcept
{
    ENGINE_FUNCTION(s_inUse, 35593);
    return s_inUse(this, aFormId);
}

uint32_t BGSSaveLoadGame::ChangeFlags(const TESForm& acForm, uint32_t aMask) const noexcept
{
    uint32_t flags = 0;
    for (uint32_t left = aMask; left; left &= left - 1)
        if (const uint32_t cBit = left & ~(left - 1); HasChange(acForm, cBit))
            flags |= cBit;
    return flags;
}

bool BGSSaveLoadGame::BeginLoading() noexcept
{
    ENGINE_FUNCTION(s_setLoading, 19378);
    return s_setLoading(this, false);
}

void BGSSaveLoadGame::EndLoading(bool aWasClear) noexcept
{
    ENGINE_FUNCTION(s_setLoading, 19378);
    s_setLoading(this, aWasClear);
}
