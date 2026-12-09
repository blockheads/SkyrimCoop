#include <copy/KillMoves.h>
#include <catch2/catch.hpp>

using Step = PlainSwings::Step;

TEST_CASE("A refused kill move swings plainly once its attacker leaves the pair, for two seconds", "[copy][kill-move]")
{
    const PlainSwings::Swing cSwing{{7, 0x14}, 0x13005, 1000 + PlainSwings::cWaitMs};
    CHECK(PlainSwings::Next(cSwing, 1500, true, true) == Step::kWait); // the yielded clip still plays
    CHECK(PlainSwings::Next(cSwing, 1500, true, false) == Step::kSwing);
    CHECK(PlainSwings::Next(cSwing, 3000, true, false) == Step::kSwing); // the last moment of its wait
    CHECK(PlainSwings::Next(cSwing, 3001, true, true) == Step::kGiveUp); // a clip that never left
    CHECK(PlainSwings::Next(cSwing, 1500, false, false) == Step::kGiveUp); // its attacker gone
}

TEST_CASE("A plain swing waits from its refusal and leaves once over", "[copy][kill-move]")
{
    PlainSwings swings;
    swings.Add({7, 0x14}, 0x13005, 1000);
    swings.Add({8, 0x15}, 0x13006, 1200);
    std::vector<uint64_t> untils;
    swings.Run([&](const PlainSwings::Swing& acSwing) {
        untils.push_back(acSwing.Until);
        return acSwing.By.SessionId == 7; // the first swung
    });
    CHECK(untils == std::vector<uint64_t>{3000, 3200});
    untils.clear();
    swings.Run([&](const PlainSwings::Swing& acSwing) {
        untils.push_back(acSwing.Until);
        return false;
    });
    CHECK(untils == std::vector<uint64_t>{3200});
    swings.Clear();
    swings.Run([&](const PlainSwings::Swing&) {
        FAIL("cleared");
        return true;
    });
}

TEST_CASE("A dead taken victim is kept until its body rests, or the bound", "[copy][kill-move][kept-corpse]")
{
    using Step = KeptCorpse::Step;
    STATIC_REQUIRE(KeptCorpse::Next(false, 1000, 1000) == Step::kKeep);
    STATIC_REQUIRE(KeptCorpse::Next(true, 1000, 1016) == Step::kRested);
    STATIC_REQUIRE(KeptCorpse::Next(false, 1000, 1000 + KeptCorpse::cRestBoundMs - 1) == Step::kKeep);
    STATIC_REQUIRE(KeptCorpse::Next(false, 1000, 1000 + KeptCorpse::cRestBoundMs) == Step::kGiveUp);
    // Asleep at the bound's frame: its rest still goes with it.
    STATIC_REQUIRE(KeptCorpse::Next(true, 1000, 1000 + KeptCorpse::cRestBoundMs) == Step::kRested);
}
