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

target("SkyrimCoopObjects")
    -- Link every object. A static library can drop an intercept that only registers at startup.
    set_kind("object")
    set_group("Client")
    add_rules("coop.strict")
    add_includedirs(".", "../hooks", "../engine", "../harness")
    add_sysincludedirs("../external/")
    set_pcxxheader("ClientPch.h")
    -- offsetof checks on engine structs (non-standard layout by design) and clang-cl's PCH include rule: expected.
    add_cxflags("-Wno-invalid-offsetof", "-Wno-microsoft-include", {tools = {"clang_cl"}})

    -- Every file in adapters and every installed hook is linked into the real SKSE DLL.
    add_headerfiles("**.h", "../hooks/**.h", "../adapters/**.h")
    add_files("**.cpp|skse_entry.cpp", "../hooks/**.cpp", "../adapters/**.cpp")
    -- Lifecycle bindings select their ordinary, non-reloading versions in the player build.
    add_headerfiles("../harness/HotReload/Handoff.h", "../harness/HotReload/Log.h")
    add_test_harness_define()
    if has_config("test_harness") then
        add_files("../harness/HotReload/*.cpp", "../harness/TestHarness/**.cpp")
        add_headerfiles("../harness/**.h")
    end
    add_deps("UiModels")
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
        "zlib",
        "zstd",
        "lz4")

    -- mem is header-only; vendored copy
    add_sysincludedirs("../external/mem", {public = false})

    -- RmlUi (the in-game UI, Code/plugin/Ui)
    add_packages("rmlui")
    add_syslinks("bcrypt", "d3dcompiler", "windowscodecs", "ole32", "version", "dbghelp", "kernel32", "dxguid", "dinput8", "d3d11", "shell32")
target_end()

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
