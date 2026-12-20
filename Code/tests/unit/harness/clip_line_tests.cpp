#include <catch2/catch.hpp>
#include <harness/TestHarness/Play/ClipLine.h>

using namespace TestHarness;

TEST_CASE("The clip line times each copy's files and counts the updates that passed it over", "[harness][clip-line]")
{
    const int turn{}, lean{}, engine{};
    ClipLine line;
    line.Updated(std::vector<LineLoad>{{&engine, 1, true}}, 90);
    line.Asked(&lean, 7, 100);
    line.Asked(&turn, 8, 100);
    const auto find = [&](uint32_t aCopy) {
        const auto waits = line.Since(0);
        return *std::ranges::find(waits, aCopy, &ClipWait::copy);
    };
    CHECK(find(7).ahead == 1);

    // Another load first, then this copy's own. Both are the line working.
    line.Updated(std::vector<LineLoad>{{&lean, 5, false}, {&turn, 1, false}, {&engine, 0, true}}, 110);
    line.Updated(std::vector<LineLoad>{{&turn, 1, false}, {&lean, 0, true}}, 120);
    line.Played(7, 50, 50, true, 125); // Still on the old pose, before these files.
    line.Updated(std::vector<LineLoad>{{&turn, 0, true}}, 130);
    CHECK(find(7).finished == 130);
    CHECK(find(7).updates == 2);
    CHECK(find(7).passedOver == 0);
    CHECK(find(7).served == 1);
    CHECK(find(7).ready == 0);
    CHECK(line.AwaitsPlay(140));
    CHECK_FALSE(line.AwaitsPlay(5130));
    // Ready once it has played what was due and one job holds the rest.
    line.Played(7, 60, 90, true, 140);
    line.Played(7, 90, 120, false, 150);
    CHECK(find(7).ready == 0);
    line.Played(7, 110, 130, true, 160);
    line.Played(7, 130, 130, true, 170);
    CHECK(find(7).ready == 160);
    CHECK_FALSE(line.AwaitsPlay(170));
    CHECK(find(8).finished == 0);

    // One load that never ends is served once, however long it takes. One that joined later and went first counts.
    ClipLine stuck;
    stuck.Asked(&lean, 1, 10);
    for (uint64_t now = 11; now < 41; ++now)
        stuck.Updated(std::vector<LineLoad>{{&lean, 1, false}, {&turn, 5, true}}, now);
    stuck.Updated(std::vector<LineLoad>{{&lean, 1, false}, {&engine, 5, true}}, 41);
    CHECK(stuck.Since(0).front().ahead == 0);
    CHECK(stuck.Since(0).front().served == 2);
    CHECK(stuck.Since(0).front().updates == 31);

    // An idle line and a lower priority both pass a waiting copy over.
    line.Asked(&lean, 9, 200);
    line.Updated(std::vector<LineLoad>{{&lean, 5, false}, {&engine, 1, false}}, 210);
    CHECK(find(9).passedOver == 1);
    line.Updated(std::vector<LineLoad>{{&lean, 5, false}, {&engine, 0, true}}, 220);
    CHECK(find(9).passedOver == 2);
    CHECK(line.Since(200).size() == 1);

    // Files already in memory finish in the first update.
    line.Asked(&turn, 10, 230);
    line.Updated({}, 240);
    CHECK(find(10).finished == 240);
    CHECK(find(10).updates == 0);

    // An update between the ask and the queueing is not the end of the wait.
    line.Asked(&turn, 11, 250);
    line.Updated({}, 251);
    line.Updated(std::vector<LineLoad>{{&turn, 0, true}}, 260);
    CHECK(find(11).finished == 0);
    line.Updated({}, 270);
    CHECK(find(11).finished == 270);

    // A new reader at the same address leaves the old wait alone.
    line.Asked(&turn, 12, 280);
    line.Updated(std::vector<LineLoad>{{&turn, 0, true}}, 290);
    CHECK(find(11).finished == 270);
    CHECK(find(12).finished == 0);
    line.Clear();
    CHECK(line.Since(0).empty());
}
