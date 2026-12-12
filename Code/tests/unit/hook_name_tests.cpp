#include <catch2/catch.hpp>
#include <hooks/Hooks/HookName.h>

TEST_CASE("A hook channel uses the detour type in the compiler signature", "[diagnostics]")
{
    using Hooks::SidesDetail::DetourName;
    CHECK(
        DetourName("const char *__cdecl Hooks::SidesDetail::NameOf(void) [T = (anonymous namespace)::LockForWrite]") ==
        "LockForWrite");
    CHECK(DetourName("const char* Hooks::SidesDetail::NameOf() [with T = {anonymous}::UpdateAI; X = int]") ==
          "UpdateAI");
    CHECK(DetourName("const char *__cdecl Hooks::SidesDetail::NameOf<struct Hooks::Model<73> >(void)") == "Model<73>");
    CHECK(DetourName("auto __cdecl Hooks::SidesDetail::NameOf()::(lambda)::operator()(void) const").empty());
    CHECK(DetourName("").empty());
}
