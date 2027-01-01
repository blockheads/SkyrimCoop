local function build_encoding(name)
target(name)
    set_kind("static")
    set_group("common")
    add_includedirs(".", "../common", {public = true})
    add_headerfiles("**.h", {prefixdir = "Encoding"})
    add_files("**.cpp")
    set_pcxxheader("EncodingPch.h")
    add_rules("coop.strict", "coop.strict.safe")

    if is_plat("linux") then
        add_cxxflags("-fPIC")
    end
    if is_plat("linux") and has_config("sanitize") then
        add_cxxflags("-fsanitize=fuzzer-no-link") -- the coverage FuzzMessages steers by
    end

    add_packages("glm")
end

build_encoding("SkyrimEncoding")
