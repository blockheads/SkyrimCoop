-- GamesPch.h, forced into every file of a suite of whole games. The code of what it defines is compiled once, not in every
-- file: that halves a file's compile. Clang puts it in GamesPch.cpp's object, clang-cl in the one it makes with the header.
rule("games.pch")
    on_load(function (target)
        target:set("pcxxheader", path.join(os.scriptdir(), "GamesPch.h"))
        if target:is_plat("linux") then
            target:add("cxxflags", "-fpch-codegen", "-fpch-debuginfo")
            target:add("files", path.join(os.scriptdir(), "GamesPch.cpp"),
                       {force = {cxxflags = {"-Xclang", "-building-pch-with-obj"}}})
        else
            -- Xmake makes the header with a bare /Yc: without the header's name the object lacks some virtual functions.
            target:add("cxxflags", {"-Xclang", "-fmodules-codegen"}, {"-Xclang", "-pch-through-header=GamesPch.h"},
                       {force = true, expand = false})
            -- The time zones of <chrono> ask for "Advapi32", a name the SDK on Linux does not have.
            target:add("syslinks", "advapi32")
            target:add("ldflags", "-nodefaultlib:Advapi32.lib", {force = true})
        end
    end)
rule_end()

-- Catch2's own code and the gate's reporter, compiled once for the four suites.
target("TestMain")
    set_kind("object")
    set_group("Suites")
    add_files("main.cpp")
    add_packages("catch2")
target_end()

-- Message encoding: serialization, quantization, differentials (no game).
target("TPTests")
    set_kind("binary")
    set_group("Suites")

    add_includedirs(".")
    add_files("encoding.cpp", "encoding_fields.cpp")
    add_deps("TestMain", "SkyrimEncoding")
    add_packages("catch2", "glm", "spdlog")

includes("host_authority")
includes("client")
includes("games")
includes("peer")
if has_config("sanitize") then
    includes("fuzz")
end
