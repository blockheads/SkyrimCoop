#include <catch2/catch.hpp>
#include <join/rules/LoadProof.h>

using namespace Coop;

TEST_CASE("A native load needs the expected record, actual transition and usable player", "[load]")
{
    LoadProof proof;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Pending);
    proof.nameMatches = true;
    proof.finished = true;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Refused);
    proof.prepared = true;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Reverting);
    proof.world = true;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Failed);
    proof.recordsMatch = false;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Failed);
    proof.recordsMatch = true;
    CHECK(CheckTransfer(proof, false, false) == LoadResult::Reverting);
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Loaded);
    proof.finished = false;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Failed);
    proof.finished.reset();
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Reverting);
    CHECK(CheckTransfer(proof, true, true) == LoadResult::Reverting);
}

TEST_CASE("Only a load that never prepares can time out, and a settled main menu ends a revert",
          "[load][req:features/session:R3]")
{
    for (const auto check : {CheckHostLoad, CheckTransfer})
    {
        LoadProof proof{.nameMatches = true};
        CHECK(check(proof, false, false, true) == LoadResult::Pending);
        CHECK(check(proof, false, true, false) == LoadResult::Failed);
        proof.finished = false;
        CHECK(check(proof, false, true, true) == LoadResult::Refused);
        proof.finished.reset();
        proof.prepared = true;
        CHECK(check(proof, false, true, false) == LoadResult::Reverting);
        CHECK(check(proof, false, false, true) == LoadResult::Failed);
        proof.finished = true;
        CHECK(check(proof, false, true, false) == LoadResult::Reverting);
        CHECK(check(proof, false, true, true) == LoadResult::Failed);
        proof.world = true;
        proof.recordsMatch = true;
        CHECK(check(proof, false, true, false) == LoadResult::Reverting);
        CHECK(check(proof, true, true, false) == LoadResult::Loaded);
    }
}

TEST_CASE("Only the requested save stem and Skyrim's ESS filename complete a prepared load", "[load]")
{
    LoadProof proof;
    proof.world = proof.prepared = true;
    proof.recordsMatch = true;
    const std::string_view name = "SkyrimCoop1234";
    for (const auto* other : {"", "Other.ess", "SkyrimCoop1234.ess.bak", "SkyrimCoop1234.ess.ess",
                              "SkyrimCoop1234.skse", "../SkyrimCoop1234.ess"})
    {
        proof.finished.reset();
        proof.nameMatches = MatchesTransfer(other, name);
        CHECK(CheckTransfer(proof, true, false) == LoadResult::Reverting);
        proof.finished = true;
        CHECK(CheckTransfer(proof, true, false) == LoadResult::Failed);
    }
    proof.nameMatches = MatchesTransfer("SkyrimCoop1234.ess", name);
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Loaded);
    proof.nameMatches = MatchesTransfer(name, name);
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Loaded);
}

TEST_CASE("A second callback cannot repair a mismatched private load", "[load][req:features/session:R3]")
{
    LoadProof proof;
    const auto observe = [&](const LoadEvent& aEvent) {
        proof = ObserveLoad(proof, aEvent, "Private", "expected");
    };
    const LoadEvent entered{LoadEvent::Started, "Private.ess"};
    const LoadEvent records{.kind = LoadEvent::Records, .record = {std::make_shared<const std::string>("expected")}};
    SECTION("A different file entered first")
    {
        observe({LoadEvent::Started, "Other.ess"});
        observe(entered);
        observe({LoadEvent::Preparing});
    }
    SECTION("The right bytes arrived under a different WRLD version")
    {
        observe(entered);
        observe({LoadEvent::Preparing});
        auto other = records;
        ++other.record.version;
        observe(other);
    }
    observe(records);
    observe({LoadEvent::World});
    CHECK(CheckTransfer(proof, true, true) == LoadResult::Reverting);
    observe({LoadEvent::Finished, {}, true});
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Failed);
}

TEST_CASE("An ordinary load can predate the party but cannot reuse a previous record after preparation",
          "[load][req:features/session:R3]")
{
    LoadProof proof{.finished = true};
    CHECK(CheckHostLoad(proof, true, false) == LoadResult::Refused);
    proof.prepared = true;
    CHECK(CheckHostLoad(proof, true, false) == LoadResult::Reverting);
    proof.world = true;
    CHECK(CheckHostLoad(proof, false, false) == LoadResult::Reverting);
    CHECK(CheckHostLoad(proof, false, true) == LoadResult::Reverting);
    CHECK(CheckHostLoad(proof, true, false) == LoadResult::Loaded);
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Failed);
    proof.recordsMatch = false;
    CHECK(CheckHostLoad(proof, true, false) == LoadResult::Failed);
    proof.recordsMatch = true;
    CHECK(CheckHostLoad(proof, true, false) == LoadResult::Loaded);
    proof.finished = false;
    CHECK(CheckHostLoad(proof, true, false) == LoadResult::Failed);
}
