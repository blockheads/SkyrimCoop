#include <catch2/catch.hpp>
#include <physics/rules/Authority.h>
#include <physics/rules/Pile.h>

using namespace Coop;

TEST_CASE("Touching chains wait together and a leaning capsule holds them for at most five seconds",
          "[physics][authority][req:features/physics:E1][req:features/physics:E6]")
{
    const BodyId a{SubjectId{1}}, b{SubjectId{2}}, c{SubjectId{3}}, apart{SubjectId{4}};
    const BodyId contacts[]{a, c};
    std::map<BodyId, PileMember> pile{{a, {100}}, {b, {110, 0, contacts}}, {c, {1450}}, {apart, {300}}};
    CHECK(ReadyPiles(pile, 1500) == std::set<BodyId>{apart});
    pile[c].touched = 2450;
    CHECK(ReadyPiles(pile, 2949) == std::set<BodyId>{apart});
    CHECK(ReadyPiles(pile, 2950).size() == 4);
    pile[a].touched = 6400;
    CHECK(ReadyPiles(pile, 6449) == std::set<BodyId>{apart});
    CHECK(ReadyPiles(pile, 6450).size() == 4);
    pile.erase(b);
    // With b gone, a's own five seconds have already elapsed.
    CHECK(ReadyPiles(pile, 6449) == std::set<BodyId>{a, c, apart});
    pile[a].stillSince = 5000;
    CHECK(ReadyPiles(pile, 6449) == std::set<BodyId>{c, apart});
}

TEST_CASE("Ordered handoffs reject a held reference, forged spread and stale samples from either player",
          "[physics][authority][req:general/own-game-first:R4]")
{
    const PlayerId host{1}, guest{2};
    const ActorLife hand{SubjectId{9}, LifeId{2}};
    const BodySample sample{{SubjectId{77}}, ActionId{21}, 6400, BodyPhase::Loose, {SubjectId{20}}, {{{150, 10, 4}}}};
    BodyFacts facts{host, guest, true, false, true, {}, false, 1};
    LooseItem item{sample.id.subject, {}, true, Grip{host, sample.action}};
    item.pose.action = sample.action;
    facts.item = &item;
    const auto rest = SetDown(sample, host);
    BodyEdit edit{BodyChange::Spread, hand, sample, {SubjectId{88}}, ActionId{18}};
    CHECK_FALSE(DecideBody(facts, &rest, edit));
    item.grip.reset();
    facts.sourceMoving = false;
    CHECK_FALSE(DecideBody(facts, &rest, edit));
    facts.sourceMoving = true;
    edit.source = sample.id;
    CHECK_FALSE(DecideBody(facts, &rest, edit));
    edit.change = BodyChange::Touch;
    auto grant = DecideBody(facts, &rest, edit);
    REQUIRE(grant);
    grant->latest.action = ActionId{22};
    ++edit.sample.tick;
    CHECK_FALSE(AcceptBodySample(&*grant, guest, edit.sample, false));
    edit.sample.action = grant->latest.action;
    CHECK_FALSE(AcceptBodySample(&*grant, host, edit.sample, false));
    REQUIRE(AcceptBodySample(&*grant, guest, edit.sample, false));
    edit.change = BodyChange::Rest;
    edit.sample.tick = sample.tick - 1;
    CHECK_FALSE(DecideBody(facts, &*grant, edit));
    edit.sample.tick = sample.tick + 30;
    edit.sample.root.cell = SubjectId{96};
    CHECK_FALSE(DecideBody(facts, &*grant, edit));
    edit.sample.root = sample.root;
    REQUIRE(DecideBody(facts, &*grant, edit));
    edit.change = BodyChange::Place;
    CHECK_FALSE(DecideBody(facts, &*grant, edit));
    facts.sender = host;
    const auto placed = DecideBody(facts, &*grant, edit);
    REQUIRE(placed);
    CHECK(placed->resting);
}
