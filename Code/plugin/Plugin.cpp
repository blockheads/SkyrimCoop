#include <BSTimer.h>
#include <Breadcrumbs.h>
#include <CrashHandler.h>
#include <Diagnostics/Folders.h>
#include <Diagnostics/Perf.h>
#include <Diagnostics/LogRing.h>
#include <HeapHistory.h>
#include <Hooks/Diagnostics.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <HotReload/Log.h>
#include <Intercepts/FrameGuards.h>
#include <Intercepts/Frames.h>
#include <adapters/World/FrameGuards.h>
#include <physics/rules/Step.h>
#include <NvidiaUtil.h>
#include <Play/Online.h>
#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <Plugin.h>
#include <PluginPaths.h>
#include <Startup.h>
#include <VersionDb.h>
#include <core/Profile.h>
#include <deque>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>
#if COOP_TEST_HARNESS
#include <TestHarness/TestHarness.h>
#endif

Plugin::Plugin()
{
    // Show UTF-8 names correctly in the console.
    SetConsoleOutputCP(CP_UTF8);

    const auto logPath = PluginPaths::GetDirectory() / "logs";

    // The last run's logs as it left them, before this run's log opens: a crash or freeze becomes a report.
    // Not in test games (coop_test.py), which are killed after every run.
    const auto cMarks = Diagnostics::Folders::RunMarks();
    const bool cReports = GetEnvironmentVariableA("SKYRIMCOOP_NO_CRASH_REPORTS", nullptr, 0) == 0;
    const auto cLastRun = cReports ? Diagnostics::CrashReports::CollectLastRun(cMarks, Diagnostics::Folders::Sources(),
                                                                               PluginPaths::InstanceSuffix())
                                   : std::nullopt;
    if (cReports)
        Diagnostics::CrashReports::MarkRunning(cMarks);

    std::error_code ec;
    create_directory(logPath, ec);

    const auto rotatingLogger = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
        logPath / ("tp_client" + PluginPaths::InstanceSuffix() + ".log"), 1048576 * 5, 3);
    // rotatingLogger->set_level(spdlog::level::debug);
    const auto console = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    console->set_pattern("%^[%H:%M:%S.%e] [%l] [tid %t] %$ %v");

    const auto logger = CoopReload::MakeLogger({console, rotatingLogger, Diagnostics::MakePluginLogSink()});
    set_default_logger(logger);
    // e.g. SKYRIMCOOP_LOG_LEVEL=debug (set by scripts/coop_test.py)
    char level[16]{};
    if (GetEnvironmentVariableA("SKYRIMCOOP_LOG_LEVEL", level, sizeof(level)) > 0)
        logger->set_level(spdlog::level::from_str(level));
    // Readable while the game runs (test harness, hangs); errors land before a crash dump.
    logger->flush_on(spdlog::level::warn);
    logger->flush();

    // Prepare the crash report at startup so it is available from the main menu.
    if (cLastRun)
    {
        spdlog::warn("The last run did not end cleanly: {}", cLastRun->string());
        std::thread([] { Diagnostics::Folders::ExportNow(""); }).detach();
    }
}

Plugin::~Plugin() = default;

void Plugin::Start()
{
    // TODO: Figure out a way to un-blacklist NvCamera64.dll (see DllBlocklist.cpp). Then this hack can be removed
    if (IsNvidiaOverlayLoaded())
        ApplyNvidiaFix();
}

void Plugin::Update()
{
    // Make sure the window stays active
    POINTER_SKYRIMSE(uint32_t, bAlwaysActive, 380768);

    *bAlwaysActive = 1;

    PROFILE_FRAME();
    Profile::PlotFrame();
}

namespace
{
// Poll runs the same OnlineFrame before serving commands, unless the harness owns a loopback session.
#if COOP_TEST_HARNESS
constexpr auto kPoll = &TestHarness::Poll;
#else
constexpr auto kPoll = &Coop::Runtime::OnlineFrame;
#endif

void BetweenFrames()
{
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    static auto previous = start;
    CrashHandler::OnMainLoopTick();
    // Keep the log readable during play without a periodic worker that joins on DLL teardown.
    static auto lastFlush = start;
    if (start - lastFlush >= std::chrono::seconds(1))
    {
        spdlog::default_logger_raw()->flush();
        lastFlush = start;
    }
    (void)Coop::Runtime::FinishNativeJobs();
    kPoll();
    const auto end = Clock::now();
    if (previous != start)
    {
        using Milliseconds = std::chrono::duration<float, std::milli>;
        const auto time = std::chrono::duration_cast<std::chrono::milliseconds>(end.time_since_epoch()).count();
        Diagnostics::Frames().Add(time, Milliseconds(end - previous).count(), Milliseconds(end - start).count());
    }
    previous = end;
}

void ConnectHooks() noexcept
{
    Coop::Runtime::ConnectHooks();
    Coop::Runtime::InstallOnline();
    Hooks::SetFrameGuards({
        &Coop::Native::PositionEmitter,
        [] {
            // 77850 applies the slow motion factor to the step itself.
            if (const auto step = Coop::HavokStep(BSTimer::Get()->RealTimeDelta))
                Coop::Native::SetPhysicsStep(*step);
        },
        &Coop::Native::ClearStaleRooms,
        &Coop::Native::UpdateReplayDelays,
    });
    Hooks::SetFrameCallbacks(&BetweenFrames, [] { g_plugin->Update(); });
    HookDiagnostics::Set({.CaptureStack = &CrashHandler::CaptureStack,
                          .SetHangDiagnostic = &CrashHandler::SetHangDiagnostic,
                          .SetSpinLockWait = &CrashHandler::SetSpinLockWait},
                         HeapHistory::Connect());
}

// SKYRIMCOOP_PROBE=13408,36559: engine functions (Address Library IDs) whose calls leave crash
// breadcrumbs ("probe:13408": calls, when, thread, first argument), to see whether and in what order
// the engine ran them before a crash. No code change per investigation.
void InstallProbes()
{
    const char* pProbes = std::getenv("SKYRIMCOOP_PROBE");
    if (!pProbes)
        return;
    static std::deque<std::string> s_names; // breadcrumbs keep the pointers
    for (const char* p = pProbes; *p;)
    {
        char* pEnd = nullptr;
        const auto cId = static_cast<uint32_t>(std::strtoul(p, &pEnd, 10));
        if (pEnd == p)
            break;
        p = *pEnd == ',' ? pEnd + 1 : pEnd;
        const VersionDbPtr<void> function(cId);
        const std::string& cName = s_names.emplace_back("probe:" + std::to_string(cId));
        if (function.GetPtr() && Hooks::FunctionHookManager::GetInstance().AddProbe(function.GetPtr(), cName.c_str()))
            spdlog::warn("Probe on engine function {}", cName);
        else
            spdlog::error("Probe on engine function {}: could not hook it (unknown ID, or hooked already)", cName);
    }
}
} // namespace

void Plugin::InstallHooks()
{
    // Before any hook is added: each is wrapped so that its calls leave crash breadcrumbs.
    Hooks::SetHookObserver(&Breadcrumbs::RecordHook);
    ConnectHooks();
    Hooks::Initializer::RunAll();
    HOOK_COMMIT; // Probes install immediately. Give gameplay detours first claim on each target.
    InstallProbes();
}

void Plugin::ApplyNvidiaFix() noexcept
{
    auto d3dFeatureLevelOut = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = CreateEarlyDxDevice(&m_pDevice, &d3dFeatureLevelOut);
    if (FAILED(hr))
        spdlog::error("D3D11CreateDevice failed. Detected an NVIDIA GPU, error code={0:x}", hr);

    if (d3dFeatureLevelOut < D3D_FEATURE_LEVEL_11_0)
        spdlog::warn("Unexpected D3D11 feature level detected (< 11.0), may cause issues");
}
