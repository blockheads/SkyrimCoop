#pragma once

#include <windows.h>

#include <cstdint>
#include <type_traits>

// A DLL's export as its own function type (GetProcAddress gives a generic FARPROC), or nullptr.
template <class T> T ProcAddress(HMODULE aModule, const char* acpName) noexcept
{
    static_assert(std::is_pointer_v<T> && std::is_function_v<std::remove_pointer_t<T>>);
    // Through its address: a cast between two function types is -Wcast-function-type.
    return aModule ? reinterpret_cast<T>(reinterpret_cast<uintptr_t>(GetProcAddress(aModule, acpName))) : nullptr;
}

// An export declared in a header of ours (hotreload/Exports.h), typed by that declaration.
#define PROC_ADDRESS(aModule, Name) ProcAddress<decltype(&(Name))>(aModule, #Name)
