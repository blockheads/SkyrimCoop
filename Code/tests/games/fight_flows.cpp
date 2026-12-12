#include <array>
#include <fake/FightGames.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(FightGames,
                 "A guest's adjusted strike costs the host NPC health once and carries the selected stagger",
                 "[combat][melee-stagger][req:general/own-game-first:R3][req:general/once:R1][req:features/combat:R2]")
{
    guest.StrikeAt(guard, 32.5f, .75f);
    Frames(1);
    CHECK(guest.native.bars == std::vector{guard});
    CHECK(home.native.hits.empty());
    Frames();
    CHECK(home.native.hits == std::vector{Strike{second, guard, 32.5f, .75f, 1}});
    CHECK(home.native.health.at(guard.actor) == 147.5f);
    CHECK(home.native.retaliated == std::vector{second});
    CHECK(guest.native.hits.empty());
    auto hurt = Dressed(guard);
    hurt.state.health.current = home.native.health.at(guard.actor);
    host.Actors().Report(hurt);
    Frames(10);
    CHECK(guest.actors.actors.at(guard.actor).state.health.current == 147.5f);
    JoinThird();
    CHECK(other.actors.actors.at(guard.actor).state.health.current == 147.5f);
    CHECK(other.native.hits.empty());
    CHECK(other.native.bars.empty());
}

TEST_CASE_METHOD(FightGames, "A blocked contact carries the attacker's weapon and OnHit flags exactly once",
                 "[combat][req:general/own-game-first:R3][req:general/once:R1]")
{
    guest.native.input->Landed({second, guard, 0, 0, 0, WeaponContact{0x1a234, 9}});
    Frames(10);
    CHECK(home.native.hits == std::vector{Strike{second, guard, 0, 0, 1, WeaponContact{0x1a234, 9}}});
    CHECK(home.native.retaliated.empty());
}

TEST_CASE_METHOD(FightGames, "A refused strike spends no friendly allowance and only the excess hit forces anger",
                 "[combat][req:general/own-game-first:R3]")
{
    home.native.tolerance = 1;
    home.native.invulnerable = true;
    guest.StrikeAt(guard, 10);
    Frames(7);
    home.native.invulnerable = false;
    guest.StrikeAt(guard, 10);
    Frames(7);
    guest.StrikeAt(guard, 10);
    Frames(7);
    CHECK(home.native.enemies.at(guard.actor).hostile);
    home.native.local[guard.actor] = {guard, 1, 77, second, {second}};
    Frames(7);
    home.native.local.clear();
    Frames(7);
    CHECK_FALSE(home.native.enemies.at(guard.actor).hostile);
    home.native.tolerance.reset();
    guest.StrikeAt(guard, 10);
    Frames(7);
    CHECK(home.native.reactions == std::vector{HitReaction::None, HitReaction::Anger, HitReaction::Native});
    CHECK(home.native.health.at(guard.actor) == 150);
}

TEST_CASE_METHOD(
    FightGames, "Between players only the struck game takes the hit, with no retaliation",
    "[combat][friendly-fire][req:party/between-players:R1][req:party/between-players:R3][req:general/once:R1]")
{
    JoinThird();
    guest.StrikeAt(first, 17);
    home.StrikeAt(second, 19);
    guest.StrikeAt(third, 21);
    Frames(8);
    CHECK(home.native.hits == std::vector{Strike{second, first, 17, 0, 1}});
    CHECK(guest.native.hits == std::vector{Strike{first, second, 19, 0, 1}});
    CHECK(other.native.hits == std::vector{Strike{second, third, 21, 0, 2}});
    for (const auto* player : {&home, &guest, &other})
    {
        CHECK(player->native.retaliated.empty());
        CHECK_FALSE(player->game.InCombat());
    }
}

TEST_CASE_METHOD(FightGames, "A host group can target the guest while attacking somebody else and survives a copy warp",
                 "[combat][compass][copy-combat][req:features/combat:R2][req:party/the-partys:R7]")
{
    auto& wolf = home.native.local[guard.actor];
    wolf = {guard, 1, 0, first, {first}};
    Frames();
    CHECK_FALSE(guest.native.Dot(guard, second));
    CHECK(guest.game.InCombat());
    CHECK_FALSE(guest.game.InCombat(ben));
    wolf.enemies.push_back(second);
    Frames();
    CHECK(guest.native.Dot(guard, second));
    CHECK(guest.native.copies.at(guard.actor).target == first);
    CHECK(guest.game.InCombat(ben));
    const auto writes = guest.native.presentations.at(guard.actor);
    Frames(20);
    CHECK(guest.native.presentations.at(guard.actor) == writes);
    guest.native.copies.erase(guard.actor);
    guest.native.input->Stopped(guard);
    Frames();
    CHECK(guest.native.Dot(guard, second));
    JoinThird();
    CHECK(other.native.copies.at(guard.actor) == wolf);
    CHECK(other.game.InCombat());
    CHECK_FALSE(other.game.InCombat(cy));
    home.native.local.clear();
    Frames();
    CHECK_FALSE(guest.native.Dot(guard, second));
    CHECK_FALSE(host.InCombat());
    CHECK_FALSE(other.game.InCombat());
}

TEST_CASE_METHOD(FightGames, "A busy combat group retries briefly and a later change wakes it again",
                 "[combat][copy-combat][req:features/combat:R2]")
{
    guest.native.busy = true;
    home.native.local[guard.actor] = {guard, 1, 81, second, {second}};
    Frames(30);
    const auto attempts = guest.native.presentations.at(guard.actor);
    CHECK(attempts > 1);
    Frames(20);
    CHECK(guest.native.presentations.at(guard.actor) == attempts);
    CHECK(guest.game.LostCombatWork().groups == 1);
    guest.native.busy = false;
    home.native.local[guard.actor].state = 2;
    Frames();
    CHECK(guest.native.copies.at(guard.actor).state == 2);
}

TEST_CASE_METHOD(FightGames, "A distant player's own fight blocks the party until that player dies",
                 "[combat][copy-combat][req:party/the-partys:R7]")
{
    guest.native.local[second.actor] = {second, 2, 78, guard, {guard}};
    Frames(6);
    CHECK(host.InCombat());
    CHECK(host.InCombat(ben));
    CHECK_FALSE(host.InCombat(ana));
    CHECK(home.native.copies.at(second.actor).state == 2);
    host.SetPlayer(ben, {second, false});
    Frames();
    CHECK_FALSE(host.InCombat());
    CHECK_FALSE(guest.game.InCombat());
}

TEST_CASE_METHOD(FightGames, "A far guest can pull a guard off the host by doing more real damage",
                 "[party-aggro][combat][req:features/combat:R1][req:party/which-player:R2][req:party/which-player:R3]")
{
    home.native.local[guard.actor] = {guard, 1, 17, first, {first, second}};
    home.native.input->LostHealth(guard, first, 10);
    guest.StrikeAt(guard, 25);
    Frames(7);
    std::array candidates{Candidate{first, 1, true, false, 20}, Candidate{second, 1800, true, false, 20}};
    const auto select = [&](ActorLife aCurrent) {
        const auto& enemy = home.native.enemies.at(guard.actor);
        REQUIRE(enemy.hostile);
        return CombatCallbacks::Select(enemy, aCurrent, candidates, home.native.tick);
    };
    CHECK(select(first) == second);
    candidates[1].invisible = true;
    CHECK(select(second) == first);
    candidates[0].invisible = true;
    CHECK(select(first) == ActorLife{});
    candidates[1].invisible = false;
    CHECK(select({}) == second);
    candidates[0].invisible = false;
    home.native.input->LostHealth(guard, first, 50);
    Frames();
    CHECK(select(second) == first);
    CHECK(guest.native.enemies.empty());
    host.Actors().RetireNpc(guard);
    Frames();
    CHECK_FALSE(home.native.enemies.contains(guard.actor));
}

TEST_CASE_METHOD(FightGames, "Unavailable references delay one hit, never carry another onto a replacement life",
                 "[combat][req:general/once:R3][req:general/once:R4]")
{
    home.native.missing = true;
    guest.StrikeAt(guard, 7);
    Frames();
    CHECK(home.native.hits.empty());
    home.native.missing = false;
    Frames();
    REQUIRE(home.native.hits.size() == 1);
    home.native.missing = true;
    guest.StrikeAt(guard, 13);
    Frames();
    host.Actors().RetireNpc(guard);
    host.Actors().Report(Dressed({guard.actor, LifeId{43}}));
    Frames();
    home.native.missing = false;
    Frames();
    CHECK(home.native.hits.size() == 1);
}

TEST_CASE_METHOD(FightGames, "A returning guest with a new life on the same actor starts again at strike one",
                 "[combat][req:general/once:R3][req:general/once:R4]")
{
    guest.StrikeAt(guard, 7);
    guest.StrikeAt(guard, 8);
    Frames();
    REQUIRE(home.native.hits.size() == 2);
    host.Leave(ben);
    guests.clear();
    Frames();
    const ActorLife fresh{second.actor, LifeId{76}};
    Fighter back(cy, fresh);
    REQUIRE(host.Join(cy, {fresh}));
    guests.push_back(&back);
    back.game.Actors().Report(Dressed(fresh));
    Frames(12);
    back.StrikeAt(guard, 17);
    Frames();
    REQUIRE(home.native.hits.size() == 3);
    CHECK(home.native.hits.back() == Strike{fresh, guard, 17, 0, 1});
}

TEST_CASE_METHOD(FightGames, "A missing target expires once and late readiness cannot apply the old hit",
                 "[combat][req:general/once:R4]")
{
    home.native.missing = true;
    guest.StrikeAt(guard, 7);
    Frames(30);
    home.native.missing = false;
    Frames();
    CHECK(home.native.hits.empty());
    CHECK(host.LostCombatWork().strikes == 1);
    guest.StrikeAt(guard, 8);
    Frames();
    REQUIRE(home.native.hits.size() == 1);
    CHECK(home.native.hits.front().damage == 8);
}

TEST_CASE_METHOD(FightGames, "A late hit from a released world cannot damage the next one",
                 "[combat][req:general/once:R4]")
{
    const auto old = guest.native.input;
    REQUIRE(guest.game.ReleaseWorld());
    old->Landed({second, guard, 24});
    Frames();
    CHECK(home.native.hits.empty());
}

TEST_CASE_METHOD(FightGames, "Only a confirmed host NPC kill awards the guest, once even if the copy is rebuilding",
                 "[combat][req:party/each-players-own:R5][req:general/once:R1][req:party/who-the-player-is:R5]")
{
    guest.StrikeAt(guard, 200);
    Frames();
    CHECK(guest.native.awards.empty());
    REQUIRE(home.native.hits.size() == 1);
    const auto& hit = home.native.hits.front();
    CHECK(hit.attacker == second);
    // The protected check accepts a guest as player. Credit still belongs to the actual hitter.
    REQUIRE(CombatCallbacks::PlayerFinisher(CombatSide::OtherPlayer, CombatSide::Npc, false));
    CHECK_FALSE(CombatCallbacks::PlayerFinisher(CombatSide::World, CombatSide::Npc, false));
    auto dead = Dressed(guard);
    dead.state.dead = true;
    dead.state.health.current = 0;
    guest.native.missing = true;
    home.native.input->Killed({hit.attacker, hit.victim});
    home.native.input->Killed({hit.attacker, hit.victim});
    home.native.input->Killed({hit.attacker, first});
    host.Actors().Report(dead);
    Frames();
    CHECK(guest.native.awards.empty());
    guest.native.missing = false;
    Frames();
    CHECK(guest.native.falls == std::vector{guard});
    // The engine can recheck a protected victim on a later task with a null killer.
    Frames(5);
    CHECK(guest.native.CanFinish(guard));
    CHECK_FALSE(guest.native.CanFinish(ActorLife{guard.actor, LifeId{11}}));
    CHECK(guest.native.awards == std::vector{guard});
    CHECK(home.native.awards.empty());
    JoinThird();
    CHECK(other.native.awards.empty());
}

TEST_CASE_METHOD(FightGames, "An unconfirmed kill or an unavailable corpse cannot pay late",
                 "[combat][req:party/each-players-own:R5][req:general/once:R1]")
{
    const bool confirmed = GENERATE(false, true);
    home.native.input->Killed({second, guard});
    guest.native.missing = true;
    auto dead = Dressed(guard);
    dead.state.dead = true;
    dead.state.health.current = 0;
    if (confirmed)
        host.Actors().Report(dead);
    Frames(115);
    guest.native.missing = false;
    if (!confirmed)
        host.Actors().Report(dead);
    Frames();
    CHECK(guest.native.awards.empty());
    CHECK(guest.native.falls.empty());
    CHECK((confirmed ? guest.game : host).LostCombatWork().credits == 1);
}

TEST_CASE_METHOD(FightGames, "A player flagged in combat without a group shows the actual attackers on its copy",
                 "[combat][copy-combat][req:features/combat:E6]")
{
    home.native.local[first.actor] = {first, 1};
    home.native.local[guard.actor] = {guard, 1, 10, second, {second, first}};
    Frames(7);
    const auto& player = guest.native.copies.at(first.actor);
    REQUIRE(player.group);
    CHECK(player.enemies == std::vector{guard});
    CHECK_FALSE(guest.native.Dot(first, second));
    home.native.local[first.actor] = {first};
    home.native.local[guard.actor].enemies = {second};
    Frames(7);
    CHECK_FALSE(player.group);
    CHECK(player.enemies.empty());
}

TEST_CASE_METHOD(FightGames, "Player kills never pay, even when the host also receives a native kill event",
                 "[combat][friendly-fire][req:party/between-players:R3]")
{
    JoinThird();
    const auto credit = [&](ActorLife aTarget) {
        const auto kind = guest.actors.created.at(aTarget.actor);
        const auto side = kind == CopyKind::Player ? CombatSide::OtherPlayer : CombatSide::NpcCopy;
        return CombatCallbacks::AttackCredit(CombatSide::Here, side);
    };
    CHECK_FALSE(credit(first));
    CHECK_FALSE(credit(third));
    CHECK(credit(guard));
    guest.StrikeAt(third, 200);
    Frames(6);
    REQUIRE(other.native.health.at(third.actor) <= 0);
    home.native.input->Killed({second, third});
    other.actors.player = Dressed(third);
    other.life.Die(second);
    Frames(12);
    REQUIRE(guest.actors.actors.at(third.actor).state.dead);
    for (const auto* player : {&home, &guest, &other})
    {
        CHECK(player->native.awards.empty());
        CHECK(player->native.retaliated.empty());
        CHECK(player->game.LostCombatWork().credits == 0);
    }
}
