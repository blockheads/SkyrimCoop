-- The engine layer (docs/architecture.md): Skyrim as reversed, its structs and functions. It builds with nothing of
-- hooks, sync, the plugin or the harness on its include path, so the compiler refuses those includes;
-- scripts/check_layout.py --strict checks the rest.
target("SkyrimCoopEngine")
    -- Objects, like the plugin: every file is linked, whoever refers to it.
    set_kind("object")
    set_group("Client")
    add_rules("coop.strict")
    add_includedirs(".")
    add_sysincludedirs("../external/")
    set_pcxxheader("EnginePch.h")
    -- offsetof checks on engine structs (non-standard layout by design) and clang-cl's PCH include rule: expected.
    add_cxflags("-Wno-invalid-offsetof", "-Wno-microsoft-include", {tools = {"clang_cl"}})
    add_headerfiles("**.h")
    -- Unit tests sit beside what they test (*_tests.cpp) and build in UnitTests only.
    add_files("**.cpp|**_tests.cpp")
    add_deps("CommonLib", "BaseLib")
    add_packages("spdlog", "glm", "entt")
    add_sysincludedirs("../external/mem", {public = false})
target_end()
