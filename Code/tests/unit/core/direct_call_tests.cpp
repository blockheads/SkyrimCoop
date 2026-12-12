#include <catch2/catch.hpp>

#include <DirectCall.h>

TEST_CASE("The recorded return still follows the expected call site", "[CallSite]")
{
    uint8_t code[32]{};
    code[3] = 0xE8;
    const auto target = reinterpret_cast<uintptr_t>(code + 8);
    CHECK(DirectCall::Return(code, 8, target) == code + 8);
    CHECK_FALSE(DirectCall::Return(code, 7, target));
    CHECK_FALSE(DirectCall::Return(code, 8, target + 1));
    CHECK_FALSE(DirectCall::Return(nullptr, 8, target));
    CHECK_FALSE(DirectCall::Return(code, 0, target));
    code[3] = 0xE9;
    CHECK_FALSE(DirectCall::Return(code, 8, target));

    constexpr uint8_t indirect[]{0x41, 0xff, 0x50, 0x30};
    CHECK(DirectCall::VirtualReturn(indirect, 4, indirect) == indirect + 4);
    CHECK_FALSE(DirectCall::VirtualReturn(indirect, 3, indirect));
    CHECK_FALSE(DirectCall::VirtualReturn(indirect, 4, {}));
    CHECK_FALSE(DirectCall::VirtualReturn(nullptr, 4, indirect));
    CHECK_FALSE(DirectCall::VirtualReturn(code, 8, indirect));
}

TEST_CASE("A call site's target is read from its rel32, whoever patched it", "[CallSite]")
{
    uint8_t code[64]{};

    SECTION("a call forward and a call backward land where the displacement says")
    {
        code[16] = 0xE8;
        const int32_t cForward = 0x20;
        std::memcpy(code + 17, &cForward, 4);
        REQUIRE(DirectCall::Target(code + 16) == reinterpret_cast<uintptr_t>(code + 16 + 5 + 0x20));

        const int32_t cBackward = -21;
        std::memcpy(code + 17, &cBackward, 4);
        REQUIRE(DirectCall::Target(code + 16) == reinterpret_cast<uintptr_t>(code));
    }

    SECTION("anything but E8 is not a call we can chain onto")
    {
        code[0] = 0xE9; // a jmp: someone replaced the call
        REQUIRE_FALSE(DirectCall::Target(code).has_value());
        code[0] = 0xFF; // an indirect call
        REQUIRE_FALSE(DirectCall::Target(code).has_value());
    }
}
