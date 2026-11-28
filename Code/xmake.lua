includes("network")
includes("common")
includes("components")
includes("base")
includes("encoding")
includes("hotreload")
includes("vanilla_harness")

-- The sync layer, built for the plugin and for the tests.
includes("sync")

-- The SKSE plugin: clang-cl targeting Windows (scripts/xmake-msvc.sh).
if is_plat("windows") then
    includes("external/imgui")
    includes("plugin")
end

-- The native tests: on Linux (scripts/xmake-linux.sh), or on a Windows machine beside the plugin
-- (COOP_MSVC_TESTS=1 scripts/xmake-msvc.sh). Not in the plugin's cross-compile from Linux.
local native_tests = is_plat("linux") or is_host("windows")
if native_tests then
    includes("tests")
end

includes("ui_models")
if native_tests then
    includes("ui_workbench")
end
