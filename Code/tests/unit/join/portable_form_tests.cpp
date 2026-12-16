#include <catch2/catch.hpp>
#include <join/rules/PortableForm.h>
#include <string>

using namespace Coop::PortableForm;
using namespace std::string_literals;

namespace
{
std::string Word(uint32_t aValue)
{
    return {static_cast<char>(aValue), static_cast<char>(aValue >> 8), static_cast<char>(aValue >> 16),
            static_cast<char>(aValue >> 24)};
}

// Version 78, the player base sections seen in 1.7.104 saves, with inline little-endian IDs.
std::string BaseStart()
{
    const auto stats = "\x30\0\0\0\x32\0\x32\0\x01\0\0\0\x64\0\x64\0\0\0\0\0\x32\0\0\0"s;
    const auto spells = "\x04"s + Word(0x12fcd) + "\x04"s + Word(0xfeabc801) + "\x04"s + Word(0x13e07);
    return stats + spells + "\x08\0Prisoner"s;
}

std::string BaseBody()
{
    return BaseStart() + std::string(52, '\0') + Word(0x2f202) + Word(0x13746) + Word(0);
}
} // namespace

TEST_CASE("Player base IDs retain their full or light slot and their expected type", "[join][portable-form]")
{
    References forms;
    const auto plain = BaseBody() + "\0\x04"s + Word(0x51507) + "\0\0"s;
    CHECK(InspectBase(plain, forms) == BaseStart().size());
    CHECK(forms ==
          References{
              {0x12fcd, 22}, {0xfeabc801, 82}, {0x13e07, 119}, {0x2f202, 10}, {0x13746, 14}, {0, 14}, {0x51507, 12}});

    const auto head = "\x01"s + Word(0xa042c) + Word(0xa8b0c6) + Word(0x3b521) + "\x04"s + Word(0xfe017923);
    const auto face = "\x01"s + Word(19) + std::string(size_t{19} * 4, '\0') + Word(4) + std::string(size_t{4} * 4, '\xff');
    const auto custom = BaseBody() + head + face + "\x01";
    REQUIRE(InspectBase(custom, forms));
    REQUIRE(forms.size() == 9);
    CHECK(forms[6].second == 13);
    CHECK(forms[7].second == 7);
    CHECK(forms[8].first == 0xfe017923);
    auto noTexture = custom;
    noTexture.replace(BaseBody().size() + 9, 4, Word(0));
    REQUIRE(InspectBase(noTexture, forms));
    CHECK(forms.at(7).first == 0);
    for (size_t length = 0; length < custom.size(); ++length)
    {
        CAPTURE(length);
        CHECK_FALSE(InspectBase(std::string_view(custom).substr(0, length), forms));
    }
    CHECK_FALSE(InspectBase(custom + "x", forms));

    auto badSlider = custom;
    badSlider.replace(BaseBody().size() + head.size() + 5, 4, Word(0x7fc00000));
    CHECK_FALSE(InspectBase(badSlider, forms));
}

TEST_CASE("A created ID, invalid count or mismatched face cannot reach the player base loader", "[join][portable-form]")
{
    References forms;
    const auto base = BaseBody();
    const auto plain = base + "\0\0\0\0"s;
    REQUIRE(InspectBase(plain, forms));
    auto broken = plain;
    broken.replace(25, 4, Word(0xff000815));
    CHECK_FALSE(InspectBase(broken, forms));
    broken.replace(25, 4, Word(0));
    CHECK_FALSE(InspectBase(broken, forms));
    broken = plain;
    broken.replace(BaseStart().size() + 44, 4, Word(0x7f800000));
    CHECK_FALSE(InspectBase(broken, forms));
    CHECK_FALSE(InspectBase(base + "\0\x04"s + Word(0xff000815) + "\0\0"s, forms));
    CHECK_FALSE(InspectBase(base + "\0\x01\x04"s + std::string(size_t{256} * 4, 'p') + "\0\0"s, forms));
    CHECK_FALSE(InspectBase(
        base + "\0\0\x01"s + Word(20) + std::string(80, '\0') + Word(4) + std::string(16, '\0') + "\0"s, forms));
    CHECK_FALSE(InspectBase(base + "\0\0\0\x02"s, forms));
    broken = plain;
    broken.replace(39, 10, "\0\x04"s + std::string(1024, 'a'));
    CHECK_FALSE(InspectBase(broken, forms));
}

TEST_CASE("Large spell lists keep their count and stop at the per-list limit", "[join][portable-form]")
{
    References forms;
    const auto list = "\x01\x40"s + std::string(size_t{4096} * 4, 'a');
    const auto base = BaseBody().substr(0, 24) + list + list + list + BaseBody().substr(39) + "\0\0\0\0"s;
    REQUIRE(InspectBase(base, forms));
    CHECK(forms.size() == 3 * 4096 + 3);
    const auto tooMany =
        BaseBody().substr(0, 24) + "\x05\x40"s + std::string(size_t{4097} * 4, 'a') + base.substr(24 + list.size());
    CHECK_FALSE(InspectBase(tooMany, forms));
}

TEST_CASE("Favorites use four-byte forms, including null hotkeys, with Skyrim's three count widths",
          "[join][portable-form]")
{
    std::vector<uint32_t> forms;
    const auto data = "\x04"s + Word(0x12fcd) + "\x08"s + Word(0) + Word(0xfeabc123);
    REQUIRE(InspectGlobal(109, data, forms));
    CHECK(forms == std::vector<uint32_t>{0x12fcd, 0, 0xfeabc123});
    for (size_t length = 0; length < data.size(); ++length)
        CHECK_FALSE(InspectGlobal(109, std::string_view(data).substr(0, length), forms));
    CHECK_FALSE(InspectGlobal(109, data + "x", forms));
    CHECK(InspectGlobal(109, "\x01\x01"s + std::string(size_t{64} * 4, 'a') + Word(2), forms));
    CHECK(forms.size() == 64);
    CHECK(InspectGlobal(109, "\0\0"s, forms));
    CHECK(forms.empty());
    CHECK_FALSE(InspectGlobal(109, "\x03\0"s, forms));
    CHECK_FALSE(InspectGlobal(109, Word(UINT32_MAX - 1) + "\0"s, forms));
    CHECK_FALSE(InspectGlobal(109, "\x04"s + Word(0xff000815) + "\0"s, forms));
    CHECK_FALSE(InspectGlobal(109, "\0\x04"s + Word(0xffffffff), forms));
    CHECK_FALSE(InspectGlobal(109, "\x04\0\xcd\x7f\0"s, forms)); // legacy varint pair
}

TEST_CASE("Player globals bound the 36002 name copy and require an exact control block", "[join][portable-form]")
{
    std::vector<uint32_t> forms;
    const auto stat = Word(1) + "\x04\0"s + "Days" + '\0' + Word(5);
    CHECK(InspectGlobal(0, stat, forms));
    for (size_t length = 0; length < stat.size(); ++length)
        CHECK_FALSE(InspectGlobal(0, std::string_view(stat).substr(0, length), forms));
    CHECK_FALSE(InspectGlobal(0, stat + "x", forms));
    CHECK(InspectGlobal(0, Word(1) + "\xff\x03"s + std::string(1023 + 5, 'a'), forms));
    CHECK_FALSE(InspectGlobal(0, Word(1) + "\0\x04"s + std::string(1024 + 5, 'a'), forms));
    CHECK_FALSE(InspectGlobal(0, Word(UINT32_MAX), forms));
    CHECK(InspectGlobal(110, std::string(6, '\0'), forms));
    CHECK_FALSE(InspectGlobal(110, std::string(5, '\0'), forms));
    CHECK_FALSE(InspectGlobal(110, std::string(7, '\0'), forms));
    CHECK_FALSE(InspectGlobal(113, std::string(6, '\0'), forms));
}
