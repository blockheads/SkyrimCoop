#include <catch2/catch.hpp>
#include <join/Images.h>
#include <join/rules/CoSaveFiles.h>
#include <join/rules/Ordinary.h>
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

namespace
{
NativeSave Slot(std::string_view aParty = {})
{
    const auto game = "TESV_SAVEGAME\x0e\0\0\0\x0c\0\0\0\0\0\0\0\0\0\0\0\0\0body"s;
    const auto other = "SKSE\x01\0\0\0\x10\0\x03\x02\x80\x06\x07\x01\x01\0\0\0"
                       "TEST\x01\0\0\0\x10\0\0\0"
                       "DATA\x01\0\0\0\x04\0\0\0slot"s;
    if (aParty.empty())
        return {game, other};
    const auto file = ProjectCoSave(other, aParty);
    REQUIRE(file);
    return {game, *file};
}
} // namespace

TEST_CASE("A host rereads both files before looking up any previously shared world", "[join][save]")
{
    const auto party = "a\0b"s;
    auto files = Slot(party);
    const auto first = ReadOrdinaryImage(files).Match(&party);
    REQUIRE(first);
    SaveLibrary known;
    known.Keep(first);
    const auto same = ReadOrdinaryImage(files).Match(&party);
    REQUIRE(same);
    CHECK(known.Lookup(same->Id) == first);

    const auto slot = files.coSave.find("slot");
    REQUIRE(slot != std::string::npos);
    files.coSave[slot] = 'b';
    const auto newPlugin = ReadOrdinaryImage(files).Match(&party);
    REQUIRE(newPlugin);
    CHECK_FALSE(known.Lookup(newPlugin->Id));
    known.Keep(newPlugin);
    files.game.back() = 'a';
    const auto newBody = ReadOrdinaryImage(files).Match(&party);
    REQUIRE(newBody);
    CHECK_FALSE(known.Lookup(newBody->Id));

    known.Forget(first->Id);
    CHECK_FALSE(known.Lookup(first->Id));
    CHECK(known.Lookup(newPlugin->Id) == newPlugin);
    files.game.clear();
    CHECK_FALSE(ReadOrdinaryImage(files).Match(&party));
    files = Slot(party);
    files.coSave.pop_back();
    CHECK_FALSE(ReadOrdinaryImage(files).Match(nullptr));
}

TEST_CASE("Two ordinary files sharing one base still require their own party records", "[join][save]")
{
    const std::string empty, records = "party", changed = "later";
    const auto solo = ReadOrdinaryImage(Slot());
    const auto party = ReadOrdinaryImage(Slot(records));
    const auto later = ReadOrdinaryImage(Slot(changed));

    REQUIRE(solo.Match(nullptr));
    REQUIRE(party.Match(&records));
    REQUIRE(later.Match(&changed));
    CHECK(solo.world->Id == party.world->Id);
    CHECK(party.world->Id == later.world->Id);
    CHECK_FALSE(solo.Match(&empty));
    CHECK_FALSE(solo.Match(&records));
    CHECK_FALSE(party.Match(nullptr));
    CHECK_FALSE(party.Match(&changed));
    CHECK_FALSE(later.Match(&records));
}
