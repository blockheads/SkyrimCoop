#include <catch2/catch.hpp>
#include <join/rules/LoadProof.h>

using namespace Coop;

TEST_CASE("A native load needs the expected record, actual transition and usable player", "[load]")
{
    LoadProof proof;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Pending);
    proof.started = true;
    proof.finished = true;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Refused);
    proof.prepared = true;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Reverting);
    proof.world = true;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Reverting);
    CHECK(CheckTransfer(proof, true, true) == LoadResult::Failed);
    proof.recordsMatch = false;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Failed);
    proof.recordsMatch = true;
    CHECK(CheckTransfer(proof, false, false) == LoadResult::Reverting);
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Loaded);
    proof.finished = false;
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Failed);
    proof.finished.reset();
    CHECK(CheckTransfer(proof, true, false) == LoadResult::Reverting);
    CHECK(CheckTransfer(proof, true, true) == LoadResult::Failed);
}
