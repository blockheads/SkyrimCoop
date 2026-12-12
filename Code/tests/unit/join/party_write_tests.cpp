#include <catch2/catch.hpp>
#include <join/Images.h>
#include <join/rules/SaveRequests.h>
#include <memory>

using namespace Coop;

TEST_CASE("A party save keeps one complete set of positions and charges each guest's clock once",
          "[save][records][req:features/session:R2][req:features/session:R3]")
{
    WorldSave party;
    party.key = {WorldId{7}, ActionId{1}};
    party.story = StoryId{8};
    party.player = CharacterId{1};
    party.characters = {{party.player, {SubjectId{1}, LifeId{1}}}};
    GuestSamples samples;
    for (const uint64_t id : {2u, 3u})
    {
        auto& guest = party.characters.emplace_back();
        guest.id = CharacterId{id};
        guest.body = {SubjectId{id}, LifeId{1}};
        guest.account = id;
        guest.position = Location{SubjectId{5}, 100};
        auto& sheet = guest.sheet.emplace();
        sheet.name = "Guest";
        sheet.base = "base";
        sheet.personal.cooldowns[43] = 20;
        samples.push_back({guest.id, id, guest.body, Location{GeneratedCell(0x3c, 0, 0), 200}, 7});
    }
    const SaveAccess view{SaveMode::Host, 7, std::make_shared<const std::string>(WriteRecords(party)), samples};
    const auto bytes = WriteParty(view);
    REQUIRE(bytes);
    auto loaded = ReadRecords(*bytes);
    REQUIRE(loaded);
    REQUIRE(loaded->characters.size() == 3);
    for (size_t i = 0; i < samples.size(); ++i)
    {
        const auto& guest = loaded->characters[i + 1];
        CHECK(guest.position == samples[i].place);
        REQUIRE(guest.sheet);
        CHECK(guest.sheet->personal.cooldowns.at(43) == 13);
    }
    const auto again = WriteParty(view);
    REQUIRE(again);
    CHECK(*again == *bytes);
}
