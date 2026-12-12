#include <catch2/catch.hpp>
#include <inventory/rules/Alias.h>

using namespace Coop;
TEST_CASE("Both holders, list, life and action identify an alias result", "[req:features/items:E4]")
{
    const AliasMove move{ActionId{55},
                         PlayerId{88},
                         {SubjectId{7}, LifeId{2}},
                         {SubjectId{11}, SubjectId{12}, ItemId{13}},
                         {SubjectId{42}, LifeId{9}}};
    AliasWork pending{move, AliasOperation::Move};
    AliasObservation seen{move, AliasAccess::Observed, false, true};
    CHECK(ResolveAlias(&pending, seen) == AliasStep::Commit);
    CHECK(ResolveAlias(nullptr, seen) == AliasStep::Ignore);
    seen.move.action = ActionId{50};
    CHECK(ResolveAlias(&pending, seen) == AliasStep::Ignore);
    seen.move = move;
    seen.move.target.life = LifeId{99};
    CHECK(ResolveAlias(&pending, seen) == AliasStep::Ignore);
    seen.move = move;
    seen.atTarget = false;
    CHECK(ResolveAlias(&pending, seen) == AliasStep::Inspect);
    pending.operation = AliasOperation::Inspect;
    CHECK(ResolveAlias(&pending, seen) == AliasStep::WaitForHolders);
    seen.atSource = true;
    CHECK(ResolveAlias(&pending, seen) == AliasStep::Reject);
}
