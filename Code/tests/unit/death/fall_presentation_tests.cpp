#include <catch2/catch.hpp>
#include <death/rules/Casters.h>
#include <death/rules/Presentation.h>
#include <death/rules/Recovery.h>

using namespace Coop;

namespace
{
constexpr PlayerId host{1}, guest{2}, third{3};
constexpr ActorLife fallen{SubjectId{0x20}, LifeId{3}}, next{SubjectId{0x20}, LifeId{4}};

Representation Body(ActorLife aBody, PlayerId aOwner, bool aPlayer, bool aDead = false)
{
    Representation row;
    row.record.owner = aOwner;
    row.record.player = aPlayer;
    row.record.actor.body = aBody;
    row.record.actor.state.dead = aDead;
    row.binding = ActorKey{.body = aBody, .registration = 5, .model = 6};
    return row;
}
} // namespace

TEST_CASE("Only the registration that saw a death performs it", "[death][presentation]")
{
    const auto player = Body(fallen, guest, true);
    CHECK(WitnessedFall(fallen, &player) == player.binding);
    CHECK_FALSE(WitnessedFall(next, &player));
    CHECK_FALSE(WitnessedFall(fallen, nullptr));
    const auto npc = Body(fallen, guest, false, true);
    CHECK(WitnessedKill(npc.record, &npc) == npc.binding);
    CHECK_FALSE(WitnessedKill(player.record, &player));
    CHECK(RecordsCorpse(host, npc.record));
    CHECK_FALSE(RecordsCorpse(guest, npc.record));

    CHECK(ShowCorpse(fallen, npc.binding, 0, &npc, false) == CorpseStep::Play);
    CHECK(ShowCorpse(fallen, {}, 0, &npc, false) == CorpseStep::Rest);
    CHECK(ShowCorpse(fallen, {}, 5, &npc, false) == CorpseStep::Wait);
    CHECK(ShowCorpse(fallen, {}, 0, &npc, true) == CorpseStep::Wait);
    const auto alive = Body(fallen, guest, false);
    CHECK(ShowCorpse(fallen, {}, 0, &alive, false) == CorpseStep::Wait);
}

TEST_CASE("A downed player returns only to its next life", "[death][presentation]")
{
    CHECK(ReturnsTo(true, fallen, next));
    CHECK_FALSE(ReturnsTo(false, fallen, next));
    CHECK_FALSE(ReturnsTo(true, fallen, {fallen.actor, LifeId{5}}));
    CHECK(FallKiller(next, fallen) == next);
    CHECK(FallKiller({}, fallen) == fallen);
}

TEST_CASE("An ashen body is hidden once and shown after the revival", "[death][presentation]")
{
    DisplayFacts facts{.stage = LifeStage::Dead, .down = true, .ash = true};
    CHECK(DisplayBody(facts) == BodyDisplay::Hide);
    facts.hidden = true;
    CHECK(DisplayBody(facts) == BodyDisplay::Hold);
    facts.hidden = false;
    facts.returning = true;
    CHECK(DisplayBody(facts) == BodyDisplay::Hold);
    facts = {.stage = LifeStage::Alive, .held = true, .ash = true};
    CHECK(DisplayBody(facts) == BodyDisplay::Release);
    facts.held = false;
    CHECK(DisplayBody(facts) == BodyDisplay::Show);
    facts.ash = false;
    CHECK(DisplayBody(facts) == BodyDisplay::Keep);
}

TEST_CASE("A spectator follows a living player's current model", "[death][spectating]")
{
    auto row = Body(fallen, guest, true);
    CHECK(Watchable(row, host) == row.binding);
    CHECK_FALSE(Watchable(row, guest));
    CHECK(KeepsWatching(row.binding, &row, 0));
    CHECK_FALSE(KeepsWatching(row.binding, &row, 1));
    const auto shown = row.binding;
    row.binding->registration = 9;
    CHECK_FALSE(KeepsWatching(shown, &row, 0));
    row.binding->model = 0;
    CHECK_FALSE(Watchable(row, host));
    row = Body(fallen, guest, true, true);
    CHECK_FALSE(Watchable(row, host));
    CHECK(StoryHoldsView(false, false, true));
    CHECK_FALSE(StoryHoldsView(false, false, false));
}

TEST_CASE("The host keeps a fallen summoner until its next life", "[death][summons]")
{
    CopyView view;
    view.here = view.host = host;
    const auto row = Body(fallen, guest, true);
    CHECK(RetainCaster(view, guest, next, &row, true) == row.binding);
    CHECK_FALSE(RetainCaster(view, guest, next, &row, false));
    CHECK_FALSE(RetainCaster(view, third, next, &row, true));
    CHECK_FALSE(RetainCaster(view, guest, {next.actor, LifeId{5}}, &row, true));
    view.here = third;
    CHECK_FALSE(RetainCaster(view, guest, next, &row, true));

    CHECK(FollowCaster(guest, *row.binding, nullptr) == CasterStep::Keep);
    CHECK(FollowCaster(guest, *row.binding, &row) == CasterStep::Keep);
    const auto returned = Body(next, guest, true), replaced = Body(next, third, true);
    CHECK(FollowCaster(guest, *row.binding, &returned) == CasterStep::Return);
    CHECK(FollowCaster(guest, *row.binding, &replaced) == CasterStep::Drop);
}

TEST_CASE("A leaving host ends every guest's servants once, a guest none of them", "[death][summons]")
{
    CopyView view;
    view.here = view.host = host;
    const ActorLife other{SubjectId{0x30}, LifeId{1}};
    view.actors[next.actor] = Body(next, guest, true);
    view.actors[other.actor] = Body(other, third, true);
    const ActorKey held{.body = fallen};
    const std::vector<ActorKey> departed{ActorKey{.body = {SubjectId{0x40}, LifeId{1}}}};
    const std::vector expected{departed[0], held, *view.actors[other.actor].binding};
    CHECK(AbandonedCasters(view, departed, {{guest, held}}) == expected);
    CHECK(DepartingCaster(view, third) == view.actors[other.actor].binding);
    CHECK_FALSE(DepartingCaster(view, host));
    view.here = guest;
    CHECK(AbandonedCasters(view, departed, {{guest, held}}).empty());
}

TEST_CASE("A loading survivor stops a wipe but is no one's anchor", "[death][wipe]")
{
    std::vector<PartyLife> party{{.player = host, .alive = true, .fighting = true}, {.player = guest}};
    auto census = CountParty(party, false);
    CHECK_FALSE(census.wiped);
    CHECK(census.fighting);
    CHECK(census.standing.empty());
    party[0].place.emplace();
    CHECK(CountParty(party, false).standing.size() == 1);
    party[0].alive = false;
    census = CountParty(party, false);
    CHECK(census.wiped);
    CHECK_FALSE(census.fighting);
    party[0].alive = true;
    CHECK(CountParty(party, true).wiped);
    CHECK_FALSE(CountParty({}, false).wiped);
    CHECK(PartyFell(false, 2, 2));
    CHECK_FALSE(PartyFell(false, 0, 0));
    CHECK_FALSE(PartyFell(false, 1, 2));
    CHECK(PartyFell(true, 0, 2));
}
