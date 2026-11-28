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

-- The native tests: on Linux (scripts/xmake-linux.sh), or on Windows in their own config (windows_tests, set by
-- COOP_MSVC_TESTS=1 scripts/xmake-msvc.sh). Never in the plugin's config.
local native_tests = is_plat("linux") or has_config("windows_tests")
if native_tests then
    includes("tests")
end

includes("ui_models")
if native_tests then
    includes("ui_workbench")
end
