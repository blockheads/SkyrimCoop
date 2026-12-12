-- The test_harness option (root xmake.lua). COOP_TEST_HARNESS is always defined, 0 or 1, for
-- `#if COOP_TEST_HARNESS`.
local function add_test_harness_define()
    add_defines(has_config("test_harness") and "COOP_TEST_HARNESS=1" or "COOP_TEST_HARNESS=0")
    -- The profiler option (root xmake.lua): COOP_PROFILER for Diagnostics/Profile.h.
    add_defines(has_config("profiler") and "COOP_PROFILER=1" or "COOP_PROFILER=0")
    if has_config("profiler") then
        add_packages("tracy")
        -- The CMake package exports feature flags but omits the profiling enable define.
        add_defines("TRACY_ENABLE")
    end
end

local function build_client(name)
target(name)
    -- Objects, not a static archive: every .obj is linked into the DLL. From an archive the linker
    -- dropped the ~38 files only referenced through self-registering Hooks::Initializer hooks
    -- (ActorMagicCaster, SkyrimVM64, UI, ...), so their hooks never installed.
    set_kind("object")
    set_group("Client")
    add_rules("coop.strict")
    add_includedirs(".", "../hooks", "../engine", "../harness")
    add_sysincludedirs("../external/")
    set_pcxxheader("../hooks/ClientPch.h")
    -- offsetof checks on engine structs (non-standard layout by design) and clang-cl's PCH include rule: expected.
    add_cxflags("-Wno-invalid-offsetof", "-Wno-microsoft-include", {tools = {"clang_cl"}})

    -- Keep old intercepts out of the installer until their feature has a production owner.
    -- Every file in adapters and every installed hook is linked into the real SKSE DLL.
    add_headerfiles("**.h", "../hooks/**.h", "../adapters/**.h")
    add_files("main.cpp", "skse_globals.cpp", "Plugin.cpp", "PluginPaths.cpp", "NvidiaUtil.cpp")
    add_files("CrashHandler.cpp", "Breadcrumbs.cpp", "HeapHistory.cpp", "Diagnostics/Profile.cpp")
    add_files("Diagnostics/Folders.cpp", "Diagnostics/CrashReports.cpp", "Diagnostics/Export.cpp")
    add_files("Diagnostics/LogRing.cpp", "Diagnostics/Zip.cpp", "Diagnostics/ReportPaths.cpp")
    add_files("Diagnostics/Perf.cpp", "Diagnostics/MessageTrail.cpp", "Diagnostics/ReportFiles.cpp")
    add_files("../hooks/Hooks/FunctionHook.cpp", "../hooks/Hooks/Handoff.cpp", "../hooks/Hooks/PatchJournal.cpp", "../hooks/Hooks/Diagnostics.cpp")
    add_files("../hooks/BSCore/LockOrder.cpp", "../hooks/HookSwitch.cpp", "../hooks/LoadGameEvents.cpp", "../hooks/ContainerEvents.cpp")
    add_files("../hooks/Intercepts/*.cpp", "../adapters/**.cpp", "Play/*.cpp")
    -- HotReload/Handoff.h is used by production code either way: without the harness it is no-ops.
    add_headerfiles("../harness/HotReload/Handoff.h")
    add_test_harness_define()
    if has_config("test_harness") then
        add_files("../harness/TestHarness/Sampler.cpp", "../harness/TestHarness/HudMessages.cpp")
        add_files("../harness/TestHarness/GaitWatch.cpp", "../harness/TestHarness/ConsoleOutput.cpp")
        add_files("../harness/HotReload/*.cpp", "../harness/TestHarness/CommandServer.cpp")
        add_files("../harness/TestHarness/ControlFiles.cpp", "../harness/TestHarness/TestHarness.cpp", "../harness/TestHarness/Play/*.cpp")
        add_headerfiles("../harness/**.h")
    end
    add_deps("UiModels")
    add_files("Ui/*.cpp")
    add_deps("SkyrimEncoding", "SkyrimCoopEngine", "SkyrimCoopSync")

    -- Core dependencies (always needed)
    add_deps(
        "CommonLib",
        "BaseLib",
        "Network",
        {inherit = true}
    )

    -- Core packages
    add_packages(
        "rpmalloc",
        "spdlog",
        "enet6",
        "minhook",
        "entt",
        "glm",
        "xbyak",
        "zydis",
        "nlohmann_json",
        "snappy",
        "zlib",
        "zstd",
        "lz4")

    -- mem is header-only; vendored copy
    add_sysincludedirs("../external/mem", {public = false})

    -- RmlUi (the in-game UI, Code/plugin/Ui)
    add_packages("rmlui")
    add_syslinks("bcrypt", "d3dcompiler", "windowscodecs", "ole32", "version", "dbghelp", "kernel32", "dxguid", "dinput8", "d3d11", "shell32")
end


build_client("SkyrimCoopObjects")

-- SKSE plugin DLL: links every client object and exports the SKSE entry points
-- (SKSEPlugin_Version, SKSEPlugin_Load, DllMain).
target("SkyrimCoopPlugin")
    -- The PDB by name only: no build machine path in a released DLL.
    if is_plat("windows") then
        add_shflags("/PDBALTPATH:%_PDB%", {force = true})
        -- The gate's build drops each function no caller reaches and lists what is left in SkyrimCoop.map, for
        -- scripts/dead_code.py. No folding (ICF): two equal functions keep their own names.
        if is_mode("dev") then
            add_shflags("/opt:ref", "/opt:noicf", "/map", {force = true})
        end
    end
    set_kind("shared")
    set_group("Client")
    set_basename("SkyrimCoop")
    add_files("skse_entry.cpp")
    add_test_harness_define()
    add_deps("SkyrimCoopObjects")
    add_syslinks("gdi32", "dwmapi")
    add_rules("coop.strict")
    add_includedirs(".", "../hooks", "../engine", "../harness", "../sync", "..")
    add_sysincludedirs("../external/", "../external/mem")
target_end()
