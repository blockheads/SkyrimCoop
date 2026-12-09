// Reading a call site before hooking it (Hooks/CallSite.h; TESNPC::UpdateHeadState's callers, HeadEvents.cpp).
#include <catch2/catch.hpp>

#include <Hooks/CallSite.h>

TEST_CASE("A call site's target is read from its rel32, whoever patched it", "[CallSite]")
{
    uint8_t code[64]{};

    SECTION("a call forward and a call backward land where the displacement says")
    {
        code[16] = 0xE8;
        const int32_t cForward = 0x20;
        std::memcpy(code + 17, &cForward, 4);
        REQUIRE(Hooks::CallTarget(code + 16) == reinterpret_cast<uintptr_t>(code + 16 + 5 + 0x20));

        const int32_t cBackward = -21;
        std::memcpy(code + 17, &cBackward, 4);
        REQUIRE(Hooks::CallTarget(code + 16) == reinterpret_cast<uintptr_t>(code));
    }

    SECTION("anything but E8 is not a call we can chain onto")
    {
        code[0] = 0xE9; // a jmp: someone replaced the call
        REQUIRE_FALSE(Hooks::CallTarget(code).has_value());
        code[0] = 0xFF; // an indirect call
        REQUIRE_FALSE(Hooks::CallTarget(code).has_value());
    }
}
