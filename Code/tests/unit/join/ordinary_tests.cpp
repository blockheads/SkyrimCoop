#include <catch2/catch.hpp>
#include <join/rules/CoSaveFiles.h>
#include <join/rules/Ordinary.h>
#include <join/OrdinaryImages.h>
#include <string>

using namespace Coop;
using namespace std::string_literals;
using namespace std::string_view_literals;

TEST_CASE("A host uses only an ordinary engine save stem or the full name reported at load", "[join][save]")
{
    for (const std::string_view stem :
         {"Quicksave0_92E593CB_1_746573746572_Tamriel_000008_20261031204500_1_1",
          "autosave3_92e593cb_1_746573746572_Tamriel_000008_20261031204500_1_1",
          "Save4_ABC467A6_0_7363726F6D626F6E697573_RiftenWorld_000123_20261108211500_1_1",
          "Save1_AADE737C_0_507269736F6E6572_Tamriel_000005_20251102180742_1_1",
          "Save2_00000000_1_4368726973204372696E676C65_IvarsteadVilemyrInn_000014_20261031195031_1_1",
          "inn before-trade"})
    {
        const auto leaf = std::string(stem) + ".ess";
        CHECK(OrdinaryStem(stem, false) == stem);
        CHECK(OrdinaryStem(leaf, true) == stem);
        CHECK(OrdinaryStem(leaf, false).empty());
        CHECK(OrdinaryStem(stem, true).empty());
    }

    for (const std::string_view stem :
         {"", "SkyrimCoopJoin", "skYRImCoop1234567890abcdef", "SKYRIMCOOPWipe", "CON", "com1", "nul", "LPT9", " C",
          "x ", "save.ess", "slot.bak", "a/b", "..\\old", "c:save", "x:part", "SKYRIM~1", "?", "*"})
    {
        CHECK(OrdinaryStem(stem, false).empty());
        CHECK(OrdinaryStem(std::string(stem) + ".ess", true).empty());
    }
    CHECK(OrdinaryStem("a\0b"sv, false).empty());
    CHECK(OrdinaryStem(std::string(300, 'x'), false).empty());
}

TEST_CASE("Both files must be present and the save must replace both previous versions", "[join][save]")
{
    const PairStamp previous{{1, 100, 1, 2, 1000}, {1, 101, 1, 2, 300}};
    auto next = previous;
    CHECK_FALSE(ReplacedPair(previous, next));
    ++next.side.modified;
    CHECK_FALSE(ReplacedPair(previous, next));
    next.game.index = next.side.index;
    CHECK_FALSE(ReplacedPair(previous, next)); // A second name for the sidecar is not a new game file.
    ++next.game.index;
    CHECK(ReplacedPair(previous, next));
    CHECK(ReplacedPair({}, next));
    next.side = previous.side;
    CHECK_FALSE(ReplacedPair(previous, next));
    next.side = {};
    CHECK_FALSE(CompletePair(next));
    next = previous;
    next.side = next.game;
    CHECK_FALSE(CompletePair(next));
    next = previous;
    next.game.size = SaveTransfer::kMaxSave;
    CHECK_FALSE(CompletePair(next));
    next.game.size = 0;
    CHECK_FALSE(CompletePair(next));
}

TEST_CASE("Solo loads require true absence and a party image requires exact WRLD bytes", "[join][save]")
{
    const auto solo = "SKSE\x01\0\0\0\x10\0\x03\x02\x80\x06\x07\x01\0\0\0\0"s;
    const auto party = "abc\0d"s;
    const auto stale = "abc\0e"s;
    const auto container = ProjectCoSave(solo, party);
    REQUIRE(container);
    CHECK(MatchesOrdinary(OrdinaryRecords(*container), &party));
    CHECK_FALSE(MatchesOrdinary(OrdinaryRecords(*container), &stale));
    CHECK_FALSE(MatchesOrdinary(OrdinaryRecords(*container), nullptr));
    CHECK(MatchesOrdinary(OrdinaryRecords(solo), nullptr));
    CHECK_FALSE(MatchesOrdinary(OrdinaryRecords(solo), &party));
    CHECK_FALSE(MatchesOrdinary(OrdinaryRecords("SKSE"), nullptr));
    auto legacy = *container;
    legacy.replace(32, 4, "RAHC");
    CHECK_FALSE(MatchesOrdinary(OrdinaryRecords(legacy), nullptr));
    CHECK_FALSE(MatchesOrdinary(OrdinaryRecords(*container + "x"), &party));
}

TEST_CASE("A short or impossible native body cannot be prepared", "[join][save]")
{
    // Minimal version field, screenshot dimensions and compression tag, followed by both sizes.
    auto file = "TESV_SAVEGAME\x0e\0\0\0\x0c\0\0\0\0\0\0\0\0\0\0\0\x02\0"s;
    CHECK_FALSE(CompleteGame(file));
    file += "\x20\0\0\0\x04\0\0\0data"s;
    CHECK(CompleteGame(file));
    file.pop_back();
    CHECK_FALSE(CompleteGame(file));
    file[21] = 100;
    CHECK_FALSE(CompleteGame(file));
}

TEST_CASE("Inline and save-thread writes require the same file and both completion signals", "[join][save]")
{
    SaveReceipt receipt{15, 91, 0x100000022};
    CHECK_FALSE(AwaitsWrite(receipt, 0x22));
    CHECK(AwaitsWrite(receipt, receipt.file));
    SECTION("Journal write arrives before Save_Impl returns")
    {
        receipt.written = true;
        CHECK_FALSE(ReadyToPrepare(receipt, 91));
        receipt.accepted = true;
    }
    SECTION("Autosave is accepted before the rename")
    {
        receipt.accepted = true;
        CHECK_FALSE(ReadyToPrepare(receipt, 91));
        receipt.written = true;
    }
    CHECK_FALSE(AwaitsWrite(receipt, receipt.file));
    CHECK_FALSE(ReadyToPrepare(receipt, 92));
    CHECK(ReadyToPrepare(receipt, 91));
    CHECK(MayDistribute(15, 91, 15, 91));
    CHECK_FALSE(MayDistribute(15, 91, 16, 91));
    CHECK_FALSE(MayDistribute(15, 91, 15, 92));
    CHECK_FALSE(MayDistribute(15, 91, 15, 0));
    CHECK_FALSE(MayDistribute(0, 0, 0, 0));
}

TEST_CASE("An older host save stays reusable only while its exact image is held", "[join][save]")
{
    OrdinaryImages known;
    const PairStamp first{{1, 50, 2, 3, 1290}, {1, 51, 2, 3, 412}};
    const PairStamp second{{1, 60, 4, 5, 1300}, {1, 61, 4, 5, 420}};
    const auto party = "a\0b"s;
    const auto changed = "a\0c"s;
    auto older = SaveTransfer::MakeImage({"older", "other plugins"});
    const auto latest = SaveTransfer::MakeImage({"latest", "other plugins"});
    REQUIRE(older);
    REQUIRE(latest);
    known.Remember(first, SaveTransfer::Digest(party), older);
    known.Remember(second, SaveTransfer::Digest(changed), latest);

    CHECK(known.Known(first));
    CHECK(known.Match(first, &party) == older);
    CHECK(known.Match(second, &changed) == latest);
    CHECK_FALSE(known.Match(first, &changed));
    CHECK_FALSE(known.Match(first, nullptr));
    auto replaced = first;
    ++replaced.game.index;
    CHECK_FALSE(known.Known(replaced));
    replaced = first;
    ++replaced.side.modified;
    CHECK_FALSE(known.Match(replaced, &party));

    older.reset();
    CHECK_FALSE(known.Known(first));
    CHECK_FALSE(known.Match(first, &party));
    CHECK(known.Match(second, &changed) == latest);
}

TEST_CASE("Two ordinary files sharing one base still require their own party records", "[join][save]")
{
    OrdinaryImages known;
    const PairStamp solo{{1, 100, 1, 2, 350}, {1, 101, 1, 2, 40}};
    const PairStamp party{{1, 200, 3, 4, 350}, {1, 201, 3, 4, 97}};
    auto base = SaveTransfer::MakeImage({"shared", "other plugins"});
    REQUIRE(base);
    const std::string records = "party";
    const std::string empty;
    known.Remember(solo, {}, base);
    known.Remember(party, SaveTransfer::Digest(records), base);
    CHECK(known.Match(solo, nullptr) == base);
    CHECK_FALSE(known.Match(solo, &empty));
    CHECK_FALSE(known.Match(solo, &records));
    CHECK(known.Match(party, &records) == base);
    CHECK_FALSE(known.Match(party, nullptr));

    // A full distribution to another group can install a new allocation for the same image ID.
    const auto replacement = SaveTransfer::MakeImage({"shared", "other plugins"});
    REQUIRE(replacement);
    known.Remember(party, SaveTransfer::Digest(records), replacement);
    base.reset();
    CHECK(known.Match(solo, nullptr) == replacement);
    CHECK(known.Match(party, &records) == replacement);
    known.Remember({}, {}, replacement);
    CHECK_FALSE(known.Known({}));
}
