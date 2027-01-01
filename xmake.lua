set_xmakever("2.8.5")

-- Build requirements:
-- Minimum: 4GB RAM, 2 CPU cores
-- Recommended: 16GB RAM, 8+ CPU cores
-- XMake auto-detects cores for parallel jobs (-j)
-- For constrained machines: xmake -j4 (or lower)

-- No compile cache: xmake's ignores precompiled header contents, so editing a PCH header left
-- every object stale (verified with a probe symbol).
if set_policy ~= nil then
    set_policy("build.ccache", false)
end

-- c code will use c99,
set_languages("c99", "cxx23")


if is_plat("linux") then
    add_cxflags("-fPIC")
    add_cxxflags("-fpch-instantiate-templates")
end

-- Our targets build clean: a warning fails the build (packages build with their own flags).
set_warnings("all", "error")
add_vectorexts("sse", "sse2", "sse3", "ssse3")
add_vectorexts("neon")

-- build configurations
add_rules("mode.debug", "mode.releasedbg", "mode.release", "mode.dev")

-- The strict warnings (docs/design/lint.md), errors like every warning: a layer's target takes coop.strict once it
-- builds clean under them, a safe layer (sync, encoding, network) coop.strict.safe as well.
local cStrictFlags = {
    "-Wextra", "-Wconversion", "-Wsign-conversion", "-Wshorten-64-to-32", "-Wimplicit-int-conversion",
    "-Wfloat-conversion", "-Wimplicit-int-float-conversion", "-Wdouble-promotion", "-Wold-style-cast", "-Wcomma",
    "-Wshadow", "-Wshadow-uncaptured-local", "-Wshadow-field", "-Wextra-semi", "-Wzero-as-null-pointer-constant",
    "-Wmissing-prototypes", "-Wdeprecated-copy-with-dtor", "-Wdeprecated-copy-with-user-provided-dtor",
    "-Wsuggest-override", "-Wmissing-noreturn", "-Wformat=2", "-Wcast-function-type", "-Wunreachable-code-aggressive",
    "-Wdangling", "-Wreturn-stack-address", "-Wuninitialized", "-Wconditional-uninitialized", "-Wimplicit-fallthrough",
    "-Wunused", "-Wunused-member-function", "-Wunused-template",
    -- A newer clang's group an older one lacks (the Linux tests build with clang 18) is no error.
    "-Wno-missing-field-initializers", "-Wno-unknown-warning-option"}
rule("coop.strict")
    on_load(function (target)
        target:add("cxflags", cStrictFlags, {tools = {"clang", "clang_cl"}})
    end)
rule_end()
rule("coop.strict.safe")
    on_load(function (target)
        target:add("cxflags", "-Wunsafe-buffer-usage", "-Wnon-virtual-dtor", {tools = {"clang", "clang_cl"}})
        if has_config("sanitize") then -- the code under test lightly optimized: its suites run in half the time
            target:add("cxflags", "-O1", {tools = {"clang"}})
        end
    end)
rule_end()

option("skyrim_version")
    set_default("latest")
    set_values("latest", "1.7.104", "1.6.1170")
    set_showmenu(true)
    set_description("Skyrim Steam runtime (latest is 1.7.104)")
    after_check(function (option)
        if not table.contains(option:get("values"), option:value()) then
            raise("unsupported skyrim_version: %s", tostring(option:value()))
        end
    end)
option_end()
add_defines(has_config("skyrim_version") and is_config("skyrim_version", "1.6.1170")
    and "COOP_SKYRIM_1_6_1170=1" or "COOP_SKYRIM_1_6_1170=0")

if is_plat("windows") then
    -- clang-cl targeting the MSVC ABI from Linux: configure through scripts/xmake-msvc.sh,
    -- which puts build/toolchains/msvc-bin first in PATH (clang-cl, lld-link shims) and
    -- passes --sdk=build/toolchains/winsysroot (Windows SDK + MSVC CRT from xwin).
    -- Engine classes are MSVC-compiled: only an MSVC-ABI compiler gets their vtable and
    -- struct layouts right (see docs/re/systems/compiler-abi.md).
    set_arch("x64")
    add_defines("_WIN32_WINNT=0x0A00", "WINVER=0x0A00", "NOMINMAX")
    -- Static CRT like upstream: the plugin carries no VC++ runtime DLL dependency.
    set_runtimes("MT")
    set_exceptions("cxx")
    -- /Gy: a section per function, so the linker can drop (and name, scripts/dead_code.py) one no caller reaches.
    add_cxflags("/bigobj", "/Zc:__cplusplus", "/Gy", {tools = {"clang_cl", "cl"}})
    -- The CRT's "use the _s variant" deprecations, and the pragma in xmake's generated precompiled headers.
    add_defines("_CRT_SECURE_NO_WARNINGS")
    add_cxflags("-Wno-pragma-system-header-outside-header", {tools = {"clang_cl"}})
    -- Package CMake builds: Ninja instead of the Visual Studio generator.
    set_policy("package.cmake_generator.ninja", true)
end

-- dev mode: the client DLL's edit-build-test loop. NDEBUG like releasedbg, -O1 (-O2 for the DLL: a
-- big load order calls some hooks millions of times), and debug info
-- that links fast (a PDB from lld-link; -g1 elsewhere, which keeps file:line in backtraces).
rule("mode.dev")
    on_config(function (target)
        if is_mode("dev") then
            target:set("optimize", target:is_plat("windows") and "faster" or "fast")
            if target:is_plat("windows") then
                -- Inline only what is declared inline: scripts/dead_code.py takes a function without a copy for dead.
                target:add("cxflags", "/Ob1")
                -- clang-cl: PDB debug info; lld-link writes it quickly.
                target:set("symbols", "debug")
            else
                target:add("cxflags", "-g1")
            end
            target:add("defines", "NDEBUG")
        end
    end)
rule_end()

if has_config("unitybuild") then
    add_rules("c.unity_build")
    add_rules("c++.unity_build", {batchsize = 12})
end

-- direct dependencies version pinning
add_requires(
    "entt v3.10.0",
    "spdlog v1.13.0", -- on std::format (std_format below)
    "glm 0.9.9+8",
    "rpmalloc",
    "enet6",
    "nlohmann_json v3.11.3",
    "zlib v1.3.1", -- bug report zips (Diagnostics/Zip)
    "zstd v1.5.6", -- a save sent as its difference from one the guest holds (Services/SaveDelta)
    "lz4 v1.9.4"   -- reading the engine's compressed saves (Services/SaveImage)
)

-- The SKSE plugin's (mem is header-only, vendored in Code/external/mem).
if is_plat("windows") then
    add_requires("minhook v1.3.3", "xbyak v7.06")
    -- Reading natives' machine code (Papyrus/NativeReach).
    add_requires("zydis v4.1.0")
    -- The in-game UI (Code/plugin/Ui): HTML/CSS-like documents, FreeType fonts.
    add_requires("rmlui 6.2", {configs = {freetype = true}})
    -- MSVC treats __movsb as a builtin; clang-cl only declares it in <intrin.h>.
    add_requireconfs("minhook", {configs = {cflags = "/FIintrin.h"}})
    -- Match the static CRT in every package.
    add_requireconfs("*", {configs = {runtimes = "MT"}})
end

-- The native tests on Windows, in their own config (COOP_MSVC_TESTS=1 scripts/xmake-msvc.sh): never in the plugin's.
option("windows_tests")
    set_default(false)
    set_showmenu(true)
    set_description("Build the native tests with clang-cl on Windows (their own config, no harness or Tracy)")
option_end()

-- The native tests: on Linux, or on Windows with windows_tests (rmlui and zydis are the plugin's there).
if is_plat("linux") then
    add_requires("catch2 2.13.9")
    add_requires("rmlui 6.2", {configs = {freetype = true}})
    add_requires("glfw 3.4", {configs = {wayland = false}})
    add_requires("stb 2024.06.01")
    -- UnitTests: NativeReach's reading of code (CodeReach)
    add_requires("zydis v4.1.0")
elseif has_config("windows_tests") then
    add_requires("catch2 2.13.9", "glfw 3.4", "stb 2024.06.01")
    add_cxflags("-gline-tables-only", {tools = {"clang_cl"}})
end

-- spdlog formats with std::format, not its bundled fmt.
add_requireconfs("spdlog", {configs = {std_format = true}})

-- dependencies' dependencies version pinning
add_requireconfs("*.rpmalloc", { override = true })
add_requireconfs("*.cmake", { version = "3.30.2", override = true })
add_requireconfs("*.zlib", { version = "v1.3.1", override = true })

if is_mode("debug") then
    add_defines("DEBUG")
end


-- The test harness scripts/coop_test.py drives (Code/harness/TestHarness/) and the hot reload
-- (Code/harness/HotReload/, Code/hotreload/Loader.cpp). Off by default: a player's build has neither
-- the command socket nor the control files. scripts/xmake-msvc.sh turns it on.
option("test_harness")
    set_default(false)
    set_showmenu(true)
    set_description("Build the test harness and hot reload into the client (never for release)")
option_end()

-- Tracy (Code/sync/core/Profile.h): zones, plots and call stacks for `coop_test.py profile` and the Tracy
-- viewer. On in the harness's builds (scripts/xmake-msvc.sh); a playtester's package may have it (--profiler=y).
option("profiler")
    set_default(false)
    set_showmenu(true)
    set_description("Build Tracy into the client (idle until a profiler connects; localhost only)")
option_end()

-- ASan and UBSan in the native Linux build, and the fuzz target (Code/tests/fuzz): COOP_SANITIZE=1
-- scripts/xmake-linux.sh, its own config and build dir (docs/design/testing.md, Sanitizers and fuzzing).
option("sanitize")
    set_default(false)
    set_showmenu(true)
    set_description("Build the native Linux targets with ASan, UBSan and libFuzzer's coverage")
option_end()
if is_plat("linux") and has_config("sanitize") then
    -- Any UBSan report stops the test, as an ASan one does: a report fails the gate. It needs lines, not all of -g.
    add_cxflags("-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", "-gline-tables-only")
    add_ldflags("-fsanitize=address,undefined", {force = true})
    add_shflags("-fsanitize=address,undefined", {force = true})
end

if is_plat("windows") and has_config("profiler") then
    -- Started and stopped by the plugin (not in DllMain; before a hot reload unloads it). No crash handler of its
    -- own (ours and CrashLoggerSSE's), no LAN broadcast, nothing needing admin. No call stacks: resolving them
    -- holds our PDB open in the game (no relink while it runs); `profile --stacks` samples them itself.
    add_requires("tracy v0.11.1", {configs = {on_demand = true, only_localhost = true, broadcast = false,
        manual_lifetime = true, delayed_init = true, crash_handler = false, enforce_callstack = false,
        callstack = false, sampling = false, frame_image = false, vsync_capture = false, context_switch = false,
        system_tracing = false, code_transfer = false}})
end

includes("Code")
