#include <TestHarness/Play/StackFrames.h>
#include <format>
#include <string_view>
#include <windows.h>

namespace TestHarness
{
std::string StackFrame(void* apAddress)
{
    const auto address = reinterpret_cast<uintptr_t>(apAddress);
    HMODULE module{};
    char path[MAX_PATH]{};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(apAddress), &module))
    {
        const auto length = GetModuleFileNameA(module, path, MAX_PATH);
        if (length && length < MAX_PATH)
        {
            const std::string_view name(path, length);
            return std::format("{}+0x{:X}", name.substr(name.find_last_of("\\/") + 1),
                               address - reinterpret_cast<uintptr_t>(module));
        }
    }
    return std::format("0x{:X}", address);
}
} // namespace TestHarness
