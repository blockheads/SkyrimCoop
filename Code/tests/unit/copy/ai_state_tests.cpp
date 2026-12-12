#include <copy/AiState.h>
#include <catch2/catch.hpp>

using CopyAi::NextPackage;
using CopyAi::PackageStep;

TEST_CASE("A copy runs its owner's package, else the engine's do-nothing one", "[copy][ai]")
{
    CHECK(NextPackage(false, true, false, false, false) == PackageStep::Keep); // no process: nothing to run
    CHECK(NextPackage(true, true, false, false, true) == PackageStep::PutOwners);
    CHECK(NextPackage(true, true, true, false, true) == PackageStep::Keep);
    CHECK(NextPackage(true, false, false, false, false) == PackageStep::DoNothing);
    CHECK(NextPackage(true, false, false, true, false) == PackageStep::Keep);
    CHECK(NextPackage(true, false, false, true, true) == PackageStep::DoNothing); // the engine still names its own
}
