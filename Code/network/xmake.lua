-- ENet and the local endpoints shared with the Steam transport.
target("Network")
    set_kind("static")
    set_group("Libraries")
    add_files("*.cpp")
    add_rules("coop.strict", "coop.strict.safe")
    add_includedirs(".", "..", "../common", "../encoding", {public = true})
    add_headerfiles("*.h")
    add_packages("enet6", "spdlog")
    if is_plat("linux") then
        add_cxflags("-fPIC")
    end
