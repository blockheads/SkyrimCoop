// skse_entry.cpp — the DLL entry points SKSE loads the plugin through
// Bridges SKSE's plugin interface to the client's InitPlugin/StartPlugin
#include <BuildVersion.h>
#include <HotReload/Handoff.h>
#include <Play/Storage.h>
#include <adapters/Saves/Install.h>
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <CrashHandler.h>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>

#include <deque>
#include <list>
#include <map>
#include <memory>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "PluginPaths.h"
#include "Startup.h"
#include <hotreload/Exports.h>
#include "RuntimeVersion.h"
#if COOP_TEST_HARNESS
#include "TestHarness/TestHarness.h"
#endif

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

struct SKSEInterface
{
    uint32_t skseVersion;
    uint32_t runtimeVersion;
    uint32_t editorVersion;
    uint32_t isEditor;
    void* (*QueryInterface)(uint32_t aId);
    uint32_t (*GetPluginHandle)(); // only while SKSE loads its plugins
};

namespace
{
HINSTANCE s_dllInstance = nullptr;
} // namespace

extern "C" __declspec(dllexport)
const SKSEPluginVersionData SKSEPlugin_Version = {
    SKSEPluginVersionData::kVersion,
    1,
    "SkyrimCoop",
    "SkyrimCoop",
    "",
    1 << 1, // SKSE AddressLibraryV5 capability; compatibility is an exact runtime below.
    0,
    { SkyrimRuntime::PackedVersion, 0 },
    0,
};


namespace
{
// The resident hot-reload loader (Code/loader) loads a copy of this DLL from elsewhere and tells it
// where the SKSE plugin directory is.
std::filesystem::path s_pluginDirectory;
} // namespace

#if COOP_TEST_HARNESS
// The hot reload loader (Code/hotreload/Loader.cpp) runs the client from a copy outside Plugins.
extern "C" void SkyrimCoop_SetPluginDirectory(const wchar_t* apDirectory)
{
    s_pluginDirectory = apDirectory;
}
#endif

namespace
{
// abort() fast-fails, which ends the process before any exception handler (ours or the hot reload
// loader's) runs; std::terminate ends in abort(). Both leave a stack in logs/SkyrimCoopAbort*.log.
std::filesystem::path s_abortLogPath;

void LogAbort(const char* apReason)
{
    void* frames[48];
    const int cCount = CrashHandler::CaptureStack(frames, 48, 1);
    FILE* pFile = _wfopen(s_abortLogPath.c_str(), L"a");
    if (!pFile)
        return;
    fprintf(pFile, "%s (thread %lu)\n", apReason, GetCurrentThreadId());
    for (int i = 0; i < cCount; ++i)
    {
        HMODULE module = nullptr;
        char name[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               static_cast<LPCSTR>(frames[i]), &module))
            GetModuleFileNameA(module, name, sizeof(name));
        const char* pBase = strrchr(name, '\\');
        fprintf(pFile, "  backtrace #%02u %s+0x%llx\n", i, pBase ? pBase + 1 : name,
                static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(frames[i]) - reinterpret_cast<uintptr_t>(module)));
    }
    fclose(pFile);
}

void InstallAbortLogging(const std::filesystem::path& acPluginDirectory)
{
    s_abortLogPath = acPluginDirectory / "logs" / ("SkyrimCoopAbort" + PluginPaths::InstanceSuffix() + ".log");
    _set_abort_behavior(0, _CALL_REPORTFAULT); // Raise SIGABRT instead of fast-failing.
    signal(SIGABRT, [](int) { LogAbort("abort()"); });
    // The static CRT's invalid-argument path fails fast before CrashLogger or SIGABRT runs.
    // Keep its original terminal behaviour even if diagnostics themselves fail validation.
    _set_invalid_parameter_handler([](const wchar_t* apExpression, const wchar_t* apFunction,
                                      const wchar_t* apFile, unsigned aLine, uintptr_t aReserved) {
        static std::atomic_flag logging;
        if (!logging.test_and_set())
            LogAbort("CRT invalid parameter");
        _invoke_watson(apExpression, apFunction, apFile, aLine, aReserved);
    });
    std::set_terminate([] {
        LogAbort("std::terminate");
        std::_Exit(3);
    });
}
} // namespace

extern "C" bool SKSEPlugin_Load(const SKSEInterface* apSkse)
{
    if (!apSkse)
        return false;
    if (apSkse->runtimeVersion != SkyrimRuntime::PackedVersion)
    {
        const std::string message = "This SkyrimCoop build requires Skyrim " + std::string(SkyrimRuntime::Name) +
                                    ". Install the matching build for your game.";
        MessageBoxA(nullptr, message.c_str(), "SkyrimCoop: incompatible game version", MB_OK | MB_ICONERROR);
        return false;
    }

    // Data/SKSE/Plugins/SkyrimCoop.dll -> Skyrim root
    std::filesystem::path pluginDirectory = s_pluginDirectory;
    if (pluginDirectory.empty())
    {
        wchar_t dllPath[MAX_PATH]{};
        GetModuleFileNameW(s_dllInstance, dllPath, MAX_PATH);
        pluginDirectory = std::filesystem::path(dllPath).parent_path();
    }
    InstallAbortLogging(pluginDirectory);
    const std::filesystem::path gamePath = pluginDirectory.parent_path().parent_path().parent_path();
    PluginPaths::SetDirectory(pluginDirectory);
#if COOP_TEST_HARNESS
    // SKSETaskInterface (kTask = 4): { version, AddTask, AddUITask }.
    struct TaskInterface
    {
        uint32_t Version;
        void (*AddTask)(void*);
        void (*AddUITask)(void*);
    };
    const auto* pTasks = static_cast<const TaskInterface*>(apSkse->QueryInterface(4));
    TestHarness::Configure(pluginDirectory, pTasks ? pTasks->AddUITask : nullptr);
#endif

    const auto handoff = CoopReload::TakeHandoff("skse_plugin_handle");
    const auto handle = handoff ? static_cast<uint32_t>(std::strtoul(handoff->c_str(), nullptr, 10)) :
                                  apSkse->GetPluginHandle();
    if (!Coop::CoSave::Attach(apSkse->QueryInterface, handle, !handoff, Coop::Runtime::Serialization()))
        return false;
    CoopReload::HandOff("skse_plugin_handle", std::to_string(handle));
    Coop::Native::SetInstallInfo(BuildCommit(), {apSkse->runtimeVersion, apSkse->skseVersion});
    const std::string exeVersion(SkyrimRuntime::Name);

    InitPlugin(gamePath, exeVersion);
    StartPlugin();

    return true;
}

// NOLINTNEXTLINE(misc-use-internal-linkage): the CRT calls it (clang-cl gives it C linkage)
BOOL WINAPI DllMain(HINSTANCE aInstance, DWORD aReason, LPVOID apReserved)
{
    (void)apReserved;
    if (aReason == DLL_PROCESS_ATTACH)
        s_dllInstance = aInstance;
    return TRUE;
}
