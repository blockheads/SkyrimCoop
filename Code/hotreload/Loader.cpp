// SkyrimCoopLoader.dll: a resident SKSE plugin that loads the client DLL from a copy, so a rebuilt
// client can be swapped into a running game (scripts/coop_test.py reload).
//
//   Data/SKSE/Plugins/SkyrimCoopLoader.dll                    this plugin (SKSE loads it)
//   Data/SKSE/Plugins/SkyrimCoop/SkyrimCoop.dll     the client, replaced by each build
//   Data/SKSE/Plugins/SkyrimCoop/loaded/<name>.<pid>.<n>.dll  the copy actually loaded
//
// The loader hooks the engine's main loop on top of the client's hook, so it runs before any client
// code each frame. A reload (the client's "reload" command calls SkyrimCoopLoader_RequestReload)
// happens there: no client frame is on the main thread's stack while the old copy unloads itself
// (SkyrimCoop_TryUnload) and the new copy loads.
//
// The old copy is never freed. Its static CRT and rpmalloc keep fiber-local storage callbacks that
// run when any thread exits. Engine threads still inside its hooks may call the old trampolines.
// Each reload retains the copy's image, heap, observer stubs and MinHook storage.
#include <windows.h>
#include "../engine/RuntimeVersion.h"
#include "../common/ProcAddress.h"
#include "Exports.h"
#include "HookSpace.h"
#include "Request.h"

#include <MinHook.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <map>
#include <string>
#include <utility>

#define MAKE_EXE_VERSION_EX(major, minor, build, sub) \
    ((((major) & 0xFF) << 24) | (((minor) & 0xFF) << 16) | (((build) & 0xFFF) << 4) | ((sub) & 0xF))
#define MAKE_EXE_VERSION(major, minor, build) MAKE_EXE_VERSION_EX(major, minor, build, 0)

namespace
{
struct SKSEPluginVersionData
{
    enum { kVersion = 1 };
    enum
    {
        kVersionIndependent_AddressLibraryPostAE = 1 << 0,
        kVersionIndependent_StructsPost629 = 1 << 2,
    };
    enum { kVersionIndependentEx_NoStructUse = 1 << 0 };

    uint32_t dataVersion;
    uint32_t pluginVersion;
    char     name[256];
    char     author[256];
    char     supportEmail[252];
    uint32_t versionIndependenceEx;
    uint32_t versionIndependence;
    uint32_t compatibleVersions[16];
    uint32_t seVersionRequired;
};
} // namespace

extern "C" __declspec(dllexport)
const SKSEPluginVersionData SKSEPlugin_Version = {
    SKSEPluginVersionData::kVersion,
    1,
    "SkyrimCoopLoader",
    "SkyrimCoop",
    "",
    1 << 1,
    0,
    { SkyrimRuntime::PackedVersion, 0 },
    0,
};

namespace
{
using TMainLoop = short (*)(void*);

struct Client
{
    HMODULE Module = nullptr;
    decltype(&SKSEPlugin_Load) Load = nullptr;
    decltype(&SkyrimCoop_SetPluginDirectory) SetPluginDirectory = nullptr;
    decltype(&SkyrimCoop_ExtensionLayout) ExtensionLayout = nullptr;
    decltype(&SkyrimCoop_PrepareUnload) PrepareUnload = nullptr;
    decltype(&SkyrimCoop_TryUnload) TryUnload = nullptr;
    decltype(&SkyrimCoop_MissingHooks) MissingHooks = nullptr;
    decltype(&SkyrimCoop_MainLoopAddress) MainLoopAddress = nullptr;
};

HMODULE s_self = nullptr;
const SKSEInterface* s_pSkse = nullptr;
std::filesystem::path s_pluginDirectory;
Client s_client;
Client s_candidate;
void* s_pMainLoop = nullptr;
TMainLoop s_realMainLoop = nullptr;
CoopReload::Request s_request;
CoopReload::HookSpace s_space;
uint32_t s_generation = 0;
std::string s_lastError;
// State a client hands to the next one (SkyrimCoopLoader_Store/Fetch).
std::map<std::string, std::string> s_handoff;
FILE* s_pLog = nullptr;

void Log(const std::string& acLine)
{
    if (!s_pLog)
        return;
    SYSTEMTIME time;
    GetLocalTime(&time);
    fprintf(s_pLog, "[%02u:%02u:%02u.%03u] %s", time.wHour, time.wMinute, time.wSecond, time.wMilliseconds, acLine.c_str());
    fputc('\n', s_pLog);
    fflush(s_pLog);
}

std::string Narrow(const std::filesystem::path& acPath)
{
    return acPath.string();
}

std::string InstanceSuffix()
{
    char instance[64]{};
    const DWORD cLength = GetEnvironmentVariableA("SKYRIMCOOP_INSTANCE", instance, sizeof(instance));
    return cLength > 0 && cLength < sizeof(instance) ? std::string("-") + instance : std::string();
}

std::filesystem::path ClientSource()
{
    return s_pluginDirectory / "SkyrimCoop" / "SkyrimCoop.dll";
}

// This instance's copies from earlier runs.
void RemoveOldCopies(const std::filesystem::path& acDirectory, const std::string& acPrefix)
{
    std::error_code error;
    for (const auto& cEntry : std::filesystem::directory_iterator(acDirectory, error))
        if (cEntry.path().filename().string().starts_with(acPrefix))
            std::filesystem::remove(cEntry.path(), error);
}

// The candidate can coexist with the running client for the entire drain. Its globals
// must leave process-wide services, hooks and sockets to SKSEPlugin_Load.
bool LoadCopy(Client& aClient, uint32_t aGeneration)
{
    const auto cDirectory = s_pluginDirectory / "SkyrimCoop" / "loaded";
    std::error_code error;
    std::filesystem::create_directories(cDirectory, error);
    // Per instance: two test games share the install, and their Wine prefixes can hand out the
    // same process ids.
    const std::string cPrefix = "SkyrimCoop" + InstanceSuffix() + ".";
    if (aGeneration == 0)
        RemoveOldCopies(cDirectory, cPrefix);

    const auto cCopy = cDirectory / (cPrefix + std::to_string(GetCurrentProcessId()) + "." +
                                     std::to_string(aGeneration) + ".dll");
    if (!std::filesystem::copy_file(ClientSource(), cCopy, std::filesystem::copy_options::overwrite_existing, error))
    {
        s_lastError = "could not copy " + Narrow(ClientSource()) + ": " + error.message();
        return false;
    }

    aClient = {};
    aClient.Module = LoadLibraryW(cCopy.c_str());
    if (!aClient.Module)
    {
        s_lastError = "LoadLibrary failed for " + Narrow(cCopy) + " (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    aClient.Load = PROC_ADDRESS(aClient.Module, SKSEPlugin_Load);
    aClient.SetPluginDirectory = PROC_ADDRESS(aClient.Module, SkyrimCoop_SetPluginDirectory);
    aClient.ExtensionLayout = PROC_ADDRESS(aClient.Module, SkyrimCoop_ExtensionLayout);
    aClient.PrepareUnload = PROC_ADDRESS(aClient.Module, SkyrimCoop_PrepareUnload);
    aClient.TryUnload = PROC_ADDRESS(aClient.Module, SkyrimCoop_TryUnload);
    aClient.MissingHooks = PROC_ADDRESS(aClient.Module, SkyrimCoop_MissingHooks);
    aClient.MainLoopAddress = PROC_ADDRESS(aClient.Module, SkyrimCoop_MainLoopAddress);
    if (!aClient.Load || !aClient.SetPluginDirectory || !aClient.ExtensionLayout ||
        !aClient.PrepareUnload || !aClient.TryUnload || !aClient.MissingHooks || !aClient.MainLoopAddress)
    {
        s_lastError = "the client does not export the hot reload interface";
        FreeLibrary(aClient.Module); // Never started: nothing of it runs.
        aClient = {};
        return false;
    }
    Log(std::format("Loaded {}", Narrow(cCopy)));
    return true;
}

bool StartClient(const Client& acClient)
{
    acClient.SetPluginDirectory(s_pluginDirectory.c_str());
    return acClient.Load(s_pSkse);
}

short HookMainLoop(void* apThis);

// Logs a crash during a reload (the client's own crash handler is gone or not up yet).
LONG CALLBACK LogReloadCrash(EXCEPTION_POINTERS* apInfo)
{
    // Everything but C++ exceptions, debug output and thread naming: an abort() raises a
    // breakpoint or a fast-fail first, and the client's crash handler is not up to report it.
    static int s_logged = 0;
    const DWORD cCode = apInfo->ExceptionRecord->ExceptionCode;
    if (cCode == 0xE06D7363 || cCode == 0x40010006 || cCode == 0x4001000A || cCode == 0x406D1388 || s_logged >= 20)
        return EXCEPTION_CONTINUE_SEARCH;
    ++s_logged;
    const auto cAddress = reinterpret_cast<uintptr_t>(apInfo->ExceptionRecord->ExceptionAddress);
    HMODULE module = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(cAddress), &module))
        GetModuleFileNameA(module, name, sizeof(name));
    char line[512];
    snprintf(line, sizeof(line), "Exception %08lX at %s+0x%llX (access %llX)", cCode, name,
             static_cast<unsigned long long>(cAddress - reinterpret_cast<uintptr_t>(module)),
             apInfo->ExceptionRecord->NumberParameters > 1
                 ? static_cast<unsigned long long>(apInfo->ExceptionRecord->ExceptionInformation[1]) : 0ull);
    Log(line);
    return EXCEPTION_CONTINUE_SEARCH;
}

void ReserveHookSpace()
{
    const auto available = s_space.Refill();
    Log(std::format("Nearby hook space: {} free granules before refill, {} reserved ({} full swaps)",
                    available, s_space.Remaining(), s_space.Remaining() / CoopReload::HookSpace::kBlocksPerSwap));
}

// Hooks the main loop on top of the client's hook: ours runs first.
bool HookOutermost()
{
    const auto create = [] {
        return MH_CreateHook(s_pMainLoop, reinterpret_cast<void*>(&HookMainLoop), reinterpret_cast<void**>(&s_realMainLoop));
    };
    auto result = create();
    if (result == MH_ERROR_MEMORY_ALLOC && s_space.ReleaseOne())
        result = create();
    if (result != MH_OK || MH_EnableHook(s_pMainLoop) != MH_OK)
    {
        s_lastError = "could not hook the main loop";
        return false;
    }
    return true;
}

void RefuseReload()
{
    if (s_candidate.Module)
        FreeLibrary(s_candidate.Module); // The candidate has never run SKSEPlugin_Load.
    s_candidate = {};
    s_request = {};
    Log(std::format("Refused: {}", s_lastError));
}

void Reload()
{
    // Check the replacement once, before asking anyone to leave. The old client keeps its
    // hooks, game frames and command socket until its final frame says it can unload.
    if (!s_candidate.Module)
    {
        Log(std::format("Reload {}", s_generation + 1));
        ReserveHookSpace();
        if (!s_space.EnoughForSwap())
        {
            s_lastError = "insufficient space near the game for replacement hooks, restart the game";
            return RefuseReload();
        }
        if (!LoadCopy(s_candidate, s_generation + 1))
            return RefuseReload();
        if (s_candidate.ExtensionLayout() != s_client.ExtensionLayout())
        {
            s_lastError = "the actor extension layout changed: restart the game";
            return RefuseReload();
        }
    }

    const char* reason = s_client.PrepareUnload();
    const auto step = s_request.Poll(GetTickCount64(), reason == nullptr);
    if (step == CoopReload::Step::Refuse)
    {
        s_lastError = std::format("timed out waiting for {}", reason);
        return RefuseReload();
    }
    if (step != CoopReload::Step::Swap)
        return;

    void* const cCrashLogger = AddVectoredExceptionHandler(1, &LogReloadCrash);

    // Our hook sits on top of the old client's: take ours off so the old client restores the
    // engine's own bytes, then put it back on top of the new client's.
    const bool detached = MH_DisableHook(s_pMainLoop) == MH_OK;
    if (!s_client.TryUnload(detached))
    {
        s_lastError = "could not disable hooks, restart the game";
        if (detached && MH_EnableHook(s_pMainLoop) != MH_OK)
            Log("Failed to restore the loader hook");
        RemoveVectoredExceptionHandler(cCrashLogger);
        return RefuseReload();
    }

    MH_RemoveHook(s_pMainLoop);
    s_realMainLoop = nullptr;
    s_client = std::exchange(s_candidate, {});
    ++s_generation;
    s_lastError.clear();
    Log("Starting the new client");
    if (!StartClient(s_client))
        s_lastError = "the new client failed to load";
    else if (const auto missing = s_client.MissingHooks())
        s_lastError = std::format("{} required hooks missing, restart the game", missing);
    Log(std::format("Started, {} hook reservations remain", s_space.Remaining()));
    if (!HookOutermost())
    {
        // Our outer hook is absent. Finish this frame through the new client's entry point.
        s_realMainLoop = reinterpret_cast<TMainLoop>(s_pMainLoop);
        Log(std::format("Reload unavailable: {}", s_lastError));
    }
    RemoveVectoredExceptionHandler(cCrashLogger);
    Log(std::format("Reloaded: {}", s_lastError.empty() ? std::string("ok") : s_lastError));
}

short HookMainLoop(void* apThis)
{
    if (s_request.Pending())
        Reload();
    return s_realMainLoop(apThis);
}
} // namespace

extern "C" bool SkyrimCoopLoader_ReleaseHookSpace()
{
    return s_space.ReleaseOne();
}

// Called by the client (its "reload" command) on the game thread; the reload runs next frame.
extern "C" void SkyrimCoopLoader_RequestReload()
{
    s_lastError.clear(); // Pending: no error and the same generation.
    s_request.Start(GetTickCount64());
}

// Reloads done so far; the harness waits for it to go up.
extern "C" uint32_t SkyrimCoopLoader_Generation()
{
    return s_generation;
}

// Hands state to the next client: what the engine told the old one once at boot (e.g. Papyrus
// native addresses) and will not tell again. Game thread only.
extern "C" void SkyrimCoopLoader_Store(const char* apKey, const char* apData, size_t aSize)
{
    s_handoff[apKey].assign(apData, aSize);
}

// Copies up to aCapacity bytes of a stored value into apOut; returns its size, or SIZE_MAX if none.
extern "C" size_t SkyrimCoopLoader_Fetch(const char* apKey, char* apOut, size_t aCapacity)
{
    const auto cEntry = s_handoff.find(apKey);
    if (cEntry == s_handoff.end())
        return SIZE_MAX;
    memcpy(apOut, cEntry->second.data(), std::min(aCapacity, cEntry->second.size())); // NOLINT(bugprone-not-null-terminated-result): bytes, not a string
    return cEntry->second.size();
}

// Why the last reload was refused or failed, or empty.
extern "C" const char* SkyrimCoopLoader_LastError()
{
    return s_lastError.c_str();
}

extern "C" bool SKSEPlugin_Load(const SKSEInterface* apSkse)
{
    if (!apSkse)
        return false;
    s_pSkse = apSkse;

    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(s_self, path, MAX_PATH);
    s_pluginDirectory = std::filesystem::path(path).parent_path();

    std::error_code error;
    std::filesystem::create_directories(s_pluginDirectory / "logs", error);
    const auto cLogPath = s_pluginDirectory / "logs" / ("SkyrimCoopLoader" + InstanceSuffix() + ".log");
    _wfopen_s(&s_pLog, cLogPath.c_str(), L"w");

    if (MH_Initialize() != MH_OK)
    {
        Log("MinHook did not initialize");
        return false;
    }
    if (!LoadCopy(s_client, s_generation))
    {
        Log(std::format("Not loaded: {}", s_lastError));
        return false;
    }
    if (!StartClient(s_client))
    {
        Log("The client failed to load");
        return false;
    }
    s_pMainLoop = s_client.MainLoopAddress();
    if (!HookOutermost())
    {
        Log(s_lastError);
        return false;
    }
    ReserveHookSpace();
    Log("Client started");
    return true;
}

// NOLINTNEXTLINE(misc-use-internal-linkage): the CRT calls it (clang-cl gives it C linkage)
BOOL WINAPI DllMain(HINSTANCE aInstance, DWORD aReason, LPVOID)
{
    if (aReason == DLL_PROCESS_ATTACH)
        s_self = aInstance;
    return TRUE;
}
