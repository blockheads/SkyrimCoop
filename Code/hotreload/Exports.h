#pragma once

// The entry points the DLLs find in each other by name (PROC_ADDRESS): SKSE's in every plugin, the client's
// (plugin/skse_entry.cpp, harness/HotReload/PluginUnload.cpp) and hot reload's loader's (hotreload/Loader.cpp).
#include <cstddef>
#include <cstdint>

struct SKSEInterface;

extern "C"
{
    __declspec(dllexport) bool SKSEPlugin_Load(const SKSEInterface* apSkse);

    // The client's, for the loader (test builds only).
    __declspec(dllexport) void SkyrimCoop_SetPluginDirectory(const wchar_t* apDirectory);
    __declspec(dllexport) uint32_t SkyrimCoop_ExtensionLayout();
    __declspec(dllexport) uint32_t SkyrimCoop_MissingHooks();
    __declspec(dllexport) void* SkyrimCoop_MainLoopAddress();
    // On the game thread. A null reason requires a call to TryUnload on this same frame.
    // A refusal keeps the running harness available. Departure, cancellation and releasing
    // a held animation read can already have happened and are never rolled back.
    __declspec(dllexport) const char* SkyrimCoop_PrepareUnload();
    // If detours are still installed, keep the old client alive and refuse the swap.
    __declspec(dllexport) bool SkyrimCoop_TryUnload(bool aLoaderDetached);

    // The loader's, for the client.
    __declspec(dllexport) bool SkyrimCoopLoader_ReleaseHookSpace();
    __declspec(dllexport) void SkyrimCoopLoader_RequestReload();
    __declspec(dllexport) uint32_t SkyrimCoopLoader_Generation();
    __declspec(dllexport) void SkyrimCoopLoader_Store(const char* apKey, const char* apData, size_t aSize);
    __declspec(dllexport) size_t SkyrimCoopLoader_Fetch(const char* apKey, char* apOut, size_t aCapacity);
    __declspec(dllexport) const char* SkyrimCoopLoader_LastError();
}
