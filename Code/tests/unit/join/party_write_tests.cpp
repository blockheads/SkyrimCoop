#include <catch2/catch.hpp>
#include <join/Images.h>
#include <join/SavePublication.h>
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
    auto prior = party;
    for (auto& guest : prior.characters)
        if (guest.sheet)
            guest.sheet->personal.cooldowns[43] = 13;
    auto latest = prior;
    latest.characters[1].position = samples[0].place;
    const auto one = WriteRecords(latest).size();
    latest.characters[2].position = samples[1].place;
    const auto all = WriteRecords(latest);
    REQUIRE(WriteRecords(prior).size() < one);
    REQUIRE(one < all.size());

    const auto exact = WriteParty(view, all.size());
    REQUIRE(exact.bytes);
    CHECK_FALSE(exact.omittedPositions);
    CHECK(*exact.bytes == all);

    // One new cell would fit. Neither guest gets the new destination at the other's expense.
    const auto previous = WriteParty(view, one);
    REQUIRE(previous.bytes);
    CHECK(previous.omittedPositions);
    CHECK(ReadRecords(*previous.bytes) == prior);

    for (auto& guest : prior.characters)
        guest.position.reset();
    const auto smallest = WriteRecords(prior);
    const auto reduced = WriteParty(view, smallest.size());
    REQUIRE(reduced.bytes);
    CHECK(reduced.omittedPositions);
    CHECK(*reduced.bytes == smallest);
    CHECK_FALSE(WriteParty(view, smallest.size() - 1).bytes);
    CHECK(*view.records == WriteRecords(party));

    // Even without a live sample, destinations retained for absent guests can put the cache over budget.
    auto idle = view;
    idle.samples.clear();
    CHECK(WriteParty(idle).bytes == view.records);
    for (auto& guest : party.characters)
        guest.position.reset();
    const auto offline = WriteRecords(party);
    const auto stripped = WriteParty(idle, offline.size());
    REQUIRE(stripped.bytes);
    CHECK(stripped.omittedPositions);
    CHECK(*stripped.bytes == offline);
    CHECK_FALSE(WriteParty(idle, offline.size() - 1).bytes);
}

TEST_CASE("A host counts every position fallback and warns once across save boundaries",
          "[save][records][req:features/session:R3]")
{
    SavePublication saves;
    saves.Begin(SaveMode::Host, 7);
    CHECK(saves.PositionFallbacks() == 0);
    CHECK(saves.RecordPositionFallback());
    saves.Begin(SaveMode::Host, 7);
    CHECK_FALSE(saves.RecordPositionFallback());
    saves.Begin(SaveMode::Solo, 0);
    saves.Begin(SaveMode::Host, 8);
    CHECK_FALSE(saves.RecordPositionFallback());
    CHECK(saves.PositionFallbacks() == 3);
}
