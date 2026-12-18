#include <array>
#include <catch2/catch.hpp>
#include <combat/rules/Groups.h>
#include <combat/rules/Hits.h>
#include <combat/rules/Target.h>
#include <limits>

using namespace Coop;
namespace
{
constexpr ActorLife first{SubjectId{1}, LifeId{4}}, next{SubjectId{2}, LifeId{5}}, wolf{SubjectId{3}, LifeId{6}};
constexpr PlayerId guest{44}, host{29};
} // namespace

TEST_CASE("A swing belongs to its player, hazards and NPC hits to the struck player", "[HitRules]")
{
    using enum CombatSide;
    for (const auto other : {OtherPlayer, NpcCopy})
    {
        CHECK(JudgeHit(Here, other, false) == HitRoute::Relay);
        CHECK(JudgeHit(World, other, false) == HitRoute::Ignore);
        CHECK(JudgeHit(Npc, other, false) == HitRoute::Ignore);
        CHECK(JudgeHit(OtherPlayer, other, false) == HitRoute::Ignore);
    }
    CHECK(JudgeHit(Here, OtherPlayer, true) == HitRoute::Ignore);
    CHECK(JudgeHit(OtherPlayer, Here, false) == HitRoute::Ignore);
    CHECK(JudgeHit(OtherPlayer, Npc, false) == HitRoute::Ignore);
    CHECK(JudgeHit(NpcCopy, Here, false) == HitRoute::Native);
    CHECK(JudgeHit(NpcCopy, Npc, false) == HitRoute::Ignore);
    CHECK(JudgeHit(OtherPlayer, Npc, false, true) == HitRoute::Native);
    CHECK(JudgeHit(World, Here, false) == HitRoute::Native);
    CHECK(JudgeHit(World, Npc, false) == HitRoute::Native);
    CHECK(JudgeHit(World, UnboundCopy, false) == HitRoute::Ignore);
    CHECK(JudgeHit(Here, UnboundCopy, false) == HitRoute::Ignore);
    CHECK(JudgeHit(NpcCopy, NpcCopy, false) == HitRoute::Ignore);
    CHECK(JudgeHit(Npc, Npc, false) == HitRoute::Native);
    CHECK(JudgeHit(OtherPlayer, Here, false, true) == HitRoute::Native);
    CHECK(JudgeHit(Here, OtherPlayer, false, true) == HitRoute::Ignore);
}

TEST_CASE("Protected eligibility comes from the attacker or the confirmed copy death", "[HitRules]")
{
    using enum CombatSide;
    CHECK(PlayerFinisher(OtherPlayer, Npc, false));
    CHECK_FALSE(PlayerFinisher(World, Npc, true));
    CHECK_FALSE(PlayerFinisher(OtherPlayer, NpcCopy, false));
    CHECK(PlayerFinisher(World, NpcCopy, true));
    CHECK_FALSE(PlayerFinisher(World, OtherPlayer, true));
}

TEST_CASE("Only fellow player riders are passed through by weapons and projectiles", "[HitRules]")
{
    using enum CombatSide;
    CHECK(FellowRiders(OtherPlayer, Here, 71, 71));
    CHECK(FellowRiders(Here, OtherPlayer, 71, 71));
    CHECK(FellowRiders(OtherPlayer, OtherPlayer, 71, 71));
    CHECK_FALSE(FellowRiders(OtherPlayer, Here, 71, 72));
    CHECK_FALSE(FellowRiders(OtherPlayer, Here, 0, 0));
    CHECK_FALSE(FellowRiders(OtherPlayer, Here, 71, 0));
    CHECK_FALSE(FellowRiders(NpcCopy, Here, 71, 71));
    CHECK_FALSE(FellowRiders(Here, Npc, 71, 71));
}

TEST_CASE("Only a live player's fresh cross-owner strike is delivered", "[HitRules]")
{
    ActorFacts attacker{first, guest, true, true}, victim{wolf, host, false, true};
    Strike hit{first, wolf, 20, .5f, 4};
    CHECK(AcceptStrike(guest, hit, 3, attacker, victim));
    CHECK_FALSE(AcceptStrike(host, hit, 3, attacker, victim));
    CHECK_FALSE(AcceptStrike(guest, hit, 4, attacker, victim));
    victim.use = Claim{Role::Victim, ActionId{10}};
    CHECK_FALSE(AcceptStrike(guest, hit, 3, attacker, victim));
    victim.use.reset();
    hit.damage = std::numeric_limits<float>::infinity();
    CHECK_FALSE(AcceptStrike(guest, hit, 3, attacker, victim));
    hit.damage = 0;
    CHECK(AcceptStrike(guest, hit, 3, attacker, victim));
    hit.stagger = 0;
    hit.contact = WeaponContact{0x10345, 8};
    CHECK(AcceptStrike(guest, hit, 3, attacker, victim));
    hit.contact->flags = 16;
    CHECK_FALSE(AcceptStrike(guest, hit, 3, attacker, victim));
    hit.contact = WeaponContact{0xff000002, 1};
    CHECK_FALSE(AcceptStrike(guest, hit, 3, attacker, victim));
    hit.contact.reset();
    hit.stagger = .5f;
    attacker.body.life = LifeId{7};
    CHECK_FALSE(AcceptStrike(guest, hit, 3, attacker, victim));
}

TEST_CASE("A friend's multiple effects count as one offence, forgotten after peace", "[combat]")
{
    FriendlyHits hits;
    CHECK(React(hits, 0, 1) == HitReaction::None);
    CHECK(React(hits, 20, 1) == HitReaction::None);
    CHECK(React(hits, 31000, 1) == HitReaction::None);
    CHECK(React(hits, 32000, 1) == HitReaction::Anger);
    CHECK(React(hits, 33000, std::nullopt) == HitReaction::Native);
    CHECK(React(hits, 34000, 0) == HitReaction::Anger);
}

TEST_CASE("Recent harm wins at any distance, except a close contest keeps its target", "[party-aggro]")
{
    Enemy enemy{wolf};
    std::array players{Candidate{first, 10, true, false, 1}, Candidate{next, 3000, true, false, 1}};
    CHECK(ChooseTarget(enemy, next, next, players, 0) == first);
    Hurt(enemy, next, 20, 0);
    CHECK(ChooseTarget(enemy, first, next, players, 0) == next);
    Hurt(enemy, first, 22, 0);
    CHECK(ChooseTarget(enemy, next, next, players, 0) == next);
    Hurt(enemy, first, 10, 100);
    CHECK(ChooseTarget(enemy, next, next, players, 100) == first);
    Hurt(enemy, next, 12, 10000);
    CHECK(ChooseTarget(enemy, first, next, players, 10000) == next);
    players[1].invisible = true;
    CHECK(ChooseTarget(enemy, next, next, players, 10000) == first);
    players[1].invisible = false;
    players[1].sneaking = true;
    players[1].detection = 0;
    players[1].visible = true;
    CHECK(ChooseTarget(enemy, next, next, players, 10000) == first);
    CHECK(ChooseTarget(enemy, next, next, {}, 10000) == ActorLife{});
}

TEST_CASE("Only real damage refreshes a player's share of the fight",
          "[party-aggro][req:features/combat:R1]")
{
    Enemy enemy{wolf};
    Hurt(enemy, first, 10, 0);
    for (const auto rejected : {0.f, -1.f, std::numeric_limits<float>::quiet_NaN(),
                                std::numeric_limits<float>::infinity()})
    {
        Hurt(enemy, next, rejected, 4000);
        Hurt(enemy, first, rejected, 4000);
    }
    REQUIRE(enemy.injuries == std::vector<Harm>{{first, 10, 0}});
    Hurt(enemy, first, 5, 5000);
    REQUIRE(enemy.injuries.size() == 1);
    CHECK(enemy.injuries.front().amount == Approx(10)); // Half the old hit and all of the new one.
    CHECK(enemy.injuries.front().tick == 5000);
}

TEST_CASE("A lost attacker can draw the enemy back only while visible and still remembered",
          "[party-aggro][req:features/combat:R1][req:party/which-player:R4]")
{
    Enemy enemy{wolf};
    std::array players{Candidate{first, 250, true, false, 1}, Candidate{next, 30, true, true, 0}};
    auto& lost = players[1];
    lost.visible = true;
    CHECK(ChooseTarget(enemy, first, next, players, 0) == first);
    Hurt(enemy, next, 30, 0);
    CHECK(ChooseTarget(enemy, first, next, players, 0) == next);
    lost.visible = false;
    CHECK(ChooseTarget(enemy, first, next, players, 0) == first);
    lost.visible = true;
    lost.sneaking = true;
    CHECK(ChooseTarget(enemy, first, next, players, 0) == first);
    lost.sneaking = false;
    for (const auto distance : {-1.f, std::numeric_limits<float>::quiet_NaN()})
    {
        lost.distance = distance;
        CHECK(ChooseTarget(enemy, next, next, players, 0) == first);
    }
    lost.distance = 30;
    CHECK(ChooseTarget(enemy, first, next, players, 30000) == first);
}

TEST_CASE("With no player it can pick, an enemy keeps Skyrim's pick, unless that player is hidden",
          "[party-aggro][lost-in-sight][req:features/combat:R1][req:party/which-player:R4]")
{
    const Enemy enemy{wolf};
    // Orgnar's values for the guest's copy in the inn, the host just dead: lost, in plain sight, no harm done.
    std::array players{Candidate{next, 129, false, true, 1, 98.7f, false, false, true}};
    auto& seen = players.front();
    CHECK(ChooseTarget(enemy, first, next, players, 0) == next);
    CHECK(ChooseTarget(enemy, {}, next, players, 0) == next);
    seen.visible = false;
    CHECK(ChooseTarget(enemy, first, next, players, 0) == next);
    SECTION("Skyrim picked a player who is no candidate, such as the dead one")
    {
        CHECK(ChooseTarget(enemy, first, first, players, 0) == ActorLife{});
    }
    SECTION("The pick is invisible")
    {
        seen.invisible = true;
        CHECK(ChooseTarget(enemy, first, next, players, 0) == ActorLife{});
    }
    SECTION("The pick sneaks undetected")
    {
        seen.sneaking = true;
        seen.detection = 0;
        CHECK(ChooseTarget(enemy, first, next, players, 0) == ActorLife{});
    }
}

TEST_CASE("A copy joins the owner's group, repairs a warp and drops a superseded controller", "[compass]")
{
    CHECK(MatchGroup(7, 0, false, true, true, true) == GroupStep::Join);
    CHECK(MatchGroup(7, 7, false, false, true, true) == GroupStep::Start);
    CHECK(MatchGroup(7, 7, false, false, false, true) == GroupStep::Empty);
    CHECK(MatchGroup(7, 7, true, false, false, false) == GroupStep::Keep);
    CHECK(MatchGroup(7, 8, true, false, true, true) == GroupStep::Stop);
    CHECK(MatchGroup(0, 7, true, false, false, false) == GroupStep::Stop);
}

TEST_CASE("Player attacks earn neither skill nor statistics against players, but earn both against NPCs",
          "[HitRules][req:party/between-players:R3]")
{
    using enum CombatSide;
    CHECK_FALSE(AttackCredit(Here, OtherPlayer));
    CHECK_FALSE(AttackCredit(OtherPlayer, Here));
    CHECK_FALSE(AttackCredit(OtherPlayer, OtherPlayer));
    CHECK(AttackCredit(Here, NpcCopy));
    CHECK(AttackCredit(OtherPlayer, Npc));
    CHECK(AttackCredit(Npc, Here));
    CHECK(AttackCredit(World, OtherPlayer));
}

TEST_CASE("A party opponent keeps looking through a target loss and forgets damage after combat",
          "[party-aggro][req:features/combat:R1]")
{
    Enemy enemy{wolf};
    Hurt(enemy, next, 10, 200);
    CHECK_FALSE(PursuesPlayers(enemy, false, false, false, 200));
    CHECK(PursuesPlayers(enemy, true, true, false, 500));
    enemy.hostile = true;
    CHECK(PursuesPlayers(enemy, true, false, true, 1000));
    CHECK_FALSE(PursuesPlayers(enemy, true, false, false, 1000));
    CHECK_FALSE(PursuesPlayers(enemy, false, false, true, 1000));
    CHECK(KeepInjury(200, 3100, false));
    CHECK_FALSE(KeepInjury(200, 3200, false));
    CHECK(KeepInjury(200, 3200, true));
    CHECK_FALSE(KeepInjury(200, 30200, true));
}

TEST_CASE("A striker's HUD asks for the health bar at once for a blow and at each loss after it",
          "[combat][req:features/combat:R2]")
{
    CHECK(ShowsHealth(false, 180, 180));
    CHECK_FALSE(ShowsHealth(true, 180, 180));
    CHECK(ShowsHealth(true, 180, 179.5f));
    CHECK_FALSE(ShowsHealth(true, 150, 180));
}
