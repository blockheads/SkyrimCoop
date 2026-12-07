#include "ThreadUtils.h"

#include <windows.h>

namespace
{
// Looked up: older Wine has no SetThreadDescription, and an import would keep the DLL from loading.
using TSetThreadDescription = HRESULT(WINAPI*)(HANDLE, PCWSTR);
const auto s_setThreadDescription =
    reinterpret_cast<TSetThreadDescription>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription"));
} // namespace

namespace Base
{
bool SetThreadName(void* apThreadHandle, const char* apThreadName)
{
    if (!s_setThreadDescription || !apThreadName)
        return false;
    wchar_t wideName[256];
    MultiByteToWideChar(CP_UTF8, 0, apThreadName, -1, wideName, 256);
    return SUCCEEDED(s_setThreadDescription(static_cast<HANDLE>(apThreadHandle), wideName));
}
} // namespace Base
