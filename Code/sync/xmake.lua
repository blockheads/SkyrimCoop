local handlers = "*/rules/**.cpp"
local transfer = "join/SaveTransfer.cpp"

-- Pure decisions compile without a PCH, Wire library or third-party packages.
target("SkyrimCoopRules")
    set_kind("static")
    add_rules("coop.strict", "coop.strict.safe")
    add_includedirs(".", "../encoding", {public = true})
    add_files(handlers)
target_end()

-- Encoding the native save and co-save is independent of the session and character rules.
target("SkyrimSaveTransfer")
    set_kind("static")
    add_rules("coop.strict", "coop.strict.safe")
    add_files(transfer)
    add_includedirs(".", {public = true})
    add_sysincludedirs("../external")
    add_deps("SkyrimEncoding", {public = true})
    add_packages("zstd", "lz4", "zlib", "glm", {public = true})
    if is_plat("windows") then add_syslinks("bcrypt", {public = true}) end
target_end()

target("SkyrimCoopSync")
    set_kind("object")
    set_group("Client")
    add_rules("coop.strict", "coop.strict.safe")
    add_files("**.cpp")
    remove_files(handlers, transfer)
    add_deps("Network")
    add_packages("enet6")
    add_includedirs(".", {public = true})
    add_deps("SkyrimCoopRules", "SkyrimEncoding", "SkyrimSaveTransfer")
    add_packages("glm")
target_end()
