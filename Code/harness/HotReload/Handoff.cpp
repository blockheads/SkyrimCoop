#include "HotReload/Handoff.h"

#include <ProcAddress.h>
#include <hotreload/Exports.h>

namespace CoopReload
{
namespace
{
HMODULE Loader()
{
    return GetModuleHandleW(L"SkyrimCoopLoader.dll");
}
} // namespace

bool ReleaseHookSpace()
{
    const auto release = PROC_ADDRESS(Loader(), SkyrimCoopLoader_ReleaseHookSpace);
    return release && release();
}

void HandOff(const char* acpKey, const std::string& acData)
{
    if (const auto pStore = PROC_ADDRESS(Loader(), SkyrimCoopLoader_Store))
        pStore(acpKey, acData.data(), acData.size());
}

std::optional<std::string> TakeHandoff(const char* acpKey)
{
    const auto pFetch = PROC_ADDRESS(Loader(), SkyrimCoopLoader_Fetch);
    if (!pFetch)
        return std::nullopt;
    const size_t cSize = pFetch(acpKey, nullptr, 0);
    if (cSize == SIZE_MAX)
        return std::nullopt;
    std::string data(cSize, '\0');
    pFetch(acpKey, data.data(), data.size());
    return data;
}
} // namespace CoopReload
