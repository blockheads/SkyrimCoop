#include <algorithm>
#include <fake/FightGames.h>
using namespace Coop;
using namespace Coop::Tests;
namespace
{
constexpr HandCast flames{second, 0x12fcd, 1, true, true, guard};
const SpellLanding fire{second, guard, 0x12fcd, 0x13ca9, 2, 19.5f, .75f, {42, -33, 0},
                        1, true, true, LandingKind::Ordinary, 0x1000123};
constexpr ActorLife familiar{SubjectId{0x8100011223344556}, LifeId{73}};
} // namespace
TEST_CASE_METHOD(FightGames, "Held Flames follows its caster to a late arrival and stops on the original hand",
                 "[magic][join][req:general/once:R1][req:features/magic:R1]")
{
    guest.magic.input->Post(flames);
    guest.magic.input->Post(flames);
    Frames(10);
    CHECK(home.magic.casts == std::vector{flames});
    CHECK(guest.magic.casts.empty());
    JoinThird();
    CHECK(other.magic.casts == std::vector{flames});
    guest.magic.input->Post(HandCast{second, 0, 0});
    Frames();
    CHECK(home.magic.Casting(flames));
    guest.magic.input->Post(HandCast{second, 0, 1});
    Frames(9);
    for (const auto* side : {&home, &other})
    {
        CHECK(side->magic.stops == std::vector{flames});
        CHECK_FALSE(side->magic.Casting(flames));
        CHECK(side->magic.casts.size() == 1);
    }
}
TEST_CASE_METHOD(FightGames, "Ending one held spell leaves the other hand and its target intact on every copy",
                 "[magic][join][req:features/magic:R1][req:general/arriving-later:R2]")
{
    const HandCast left{second, 0x12fcc, 0, false, true, second};
    const HandCast right{second, flames.spell, 1, false, true, guard};
    guest.magic.input->Post(right);
    guest.magic.input->Post(left);
    Frames(8);
    JoinThird();
    for (const auto* side : {&home, &other})
    {
        REQUIRE(side->magic.Casting(left));
        REQUIRE(side->magic.Casting(right));
    }
    guest.magic.input->Post(HandCast{second, 0, 0});
    Frames(8);
    for (const auto* side : {&home, &other})
    {
        CHECK(side->magic.stops == std::vector{left});
        CHECK_FALSE(side->magic.Casting(left));
        CHECK(side->magic.Casting(right));
        CHECK(side->magic.casts.size() == 2);
    }
}
TEST_CASE_METHOD(FightGames,
                 "An NPC channel waits for its actor, resumes after interruption and never starts after release",
                 "[magic][join][req:features/magic:R1]")
{
    const HandCast jet{guard, 0x12fcd, 0, false, true, second};
    guest.magic.waiting = true;
    home.magic.input->Post(jet);
    Frames(8);
    JoinThird();
    CHECK(other.magic.casts == std::vector{jet});
    CHECK(guest.magic.casts.empty());
    other.magic.channels.clear();
    Frames(8);
    CHECK(other.magic.casts == std::vector{jet, jet});
    home.magic.input->Post(HandCast{guard, 0, 0});
    Frames();
    guest.magic.waiting = false;
    Frames(12);
    CHECK(guest.magic.casts.empty());
    CHECK(other.magic.stops == std::vector{jet});
}
TEST_CASE_METHOD(FightGames, "Two instant casts and two hit flashes remain distinct while their lasting effect joins",
                 "[magic][instant-visuals][join][req:general/once:R1][req:general/arriving-later:R2]")
{
    const HandCast once{second, 0x27eb6, 0, false, false, second};
    const EffectBurst flash{second, 0x13ca9};
    const AuraState held{second, {}, false, {{once.spell, flash.effect}}, {}, 100.f};
    for (int i = 0; i < 2; ++i)
    {
        guest.magic.input->Post(once);
        guest.magic.input->Post(flash);
    }
    guest.magic.Set(held);
    Frames(12);
    CHECK(home.magic.casts == std::vector{once, once});
    CHECK(home.magic.bursts == std::vector{flash, flash});
    CHECK(home.magic.known.at(second.actor) == held);
    CHECK(home.magic.shown.at(second.actor).drawn.empty());
    CHECK(guest.magic.bursts.empty());
    JoinThird();
    CHECK(other.magic.known.at(second.actor) == held);
    CHECK(other.magic.shown.at(second.actor).invisibility == 100.f);
    auto fading = held;
    fading.invisibility = 30.f;
    guest.magic.Set(fading);
    Frames();
    CHECK(home.magic.shown.at(second.actor).invisibility == 30.f);
    CHECK(other.magic.shown.at(second.actor).invisibility == 30.f);
    CHECK(other.magic.casts.empty());
    CHECK(other.magic.bursts.empty());
    guest.magic.Set({second});
    Frames();
    CHECK(home.magic.shown.at(second.actor).invisibility == 0.f);
    CHECK(other.magic.known.at(second.actor).held.empty());
    CHECK(other.magic.shown.at(second.actor).invisibility == 0.f);
}
TEST_CASE_METHOD(FightGames, "A guest's burning spell shows its own HUD the victim's health bar at each loss",
                 "[magic][combat][req:features/combat:R2]")
{
    JoinThird();
    const auto left = [&](float aHealth) {
        auto hurt = Dressed(guard);
        hurt.state.health.current = aHealth;
        host.Actors().Report(hurt);
        Frames();
        REQUIRE(guest.actors.actors.at(guard.actor).state.health.current == aHealth);
    };
    left(150);
    CHECK(guest.native.bars.empty());
    guest.magic.input->Post(fire);
    Frames(2);
    // Nothing was lost yet: a mend that lands shows no bar.
    CHECK(guest.native.bars.empty());
    left(140);
    CHECK(guest.native.bars == std::vector{guard});
    left(130);
    CHECK(guest.native.bars == std::vector{guard, guard});
    left(160);
    CHECK(guest.native.bars.size() == 2);
    CHECK(home.native.bars.empty());
    CHECK(other.native.bars.empty());
    Frames(110);
    left(120);
    CHECK(guest.native.bars.size() == 2);
}
TEST_CASE_METHOD(FightGames, "Landing carries the exact entry and cast inputs to the NPC owner, only success provokes",
                 "[magic][combat][req:features/magic:R1][req:general/own-game-first:R3]")
{
    home.magic.outcome = SpellResult::Refused;
    guest.magic.input->Post(fire);
    Frames(9);
    CHECK(home.magic.attempts == std::vector{fire});
    CHECK(home.native.reactions.empty());
    CHECK(host.SpellCounts().refused == 1);
    CHECK(host.SpellCounts().applied == 0);
    CHECK(host.SpellCounts().rejected == 0);
    home.magic.outcome = SpellResult::Attacked;
    guest.magic.input->Post(fire);
    Frames(9);
    CHECK(home.magic.applied == std::vector{fire});
    CHECK(home.native.retaliated == std::vector{second});
    CHECK(host.SpellCounts().applied == 1);
    CHECK(host.SpellCounts().refused == 1);
    CHECK(home.native.health.at(guard.actor) == 180.f);
    CHECK(guest.magic.attempts.empty());
    JoinThird();
    CHECK(other.magic.attempts.empty());
}
TEST_CASE_METHOD(FightGames,
                 "A dual heal and a hostile spell each reach just the struck player, without party aggression",
                 "[magic][friendly-fire][stamina][req:features/magic:R1][req:party/between-players:R1]")
{
    JoinThird();
    const SpellLanding heal{second, third, 0x12fcc, 0x1cea4, 1, 18.f, 1.f, {4, 5, 6}, 0, true};
    guest.magic.input->Post(heal);
    auto attack = fire;
    attack.caster = first;
    attack.target = second;
    guest.magic.outcome = SpellResult::Attacked;
    home.magic.input->Post(attack);
    Frames(10);
    CHECK(other.magic.applied == std::vector{heal});
    CHECK(guest.magic.applied == std::vector{attack});
    CHECK(home.magic.applied.empty());
    for (const auto* side : {&home, &guest, &other})
        CHECK(side->native.reactions.empty());
}
TEST_CASE_METHOD(FightGames, "Command and fear affect NPCs while paralysis also reaches a player",
                 "[magic][friendly-fire][req:party/between-players:R1]")
{
    JoinThird();
    const auto control = GENERATE(ControlEffect::Command, ControlEffect::Mind);
    auto influence = fire;
    influence.target = third;
    auto paralysis = influence;
    ++paralysis.entry;
    ++paralysis.effect;
    other.magic.control[influence.effect] = control;
    home.magic.control[influence.effect] = control;
    guest.magic.input->Post(influence);
    guest.magic.input->Post(paralysis);
    guest.magic.input->Post(fire);
    Frames(10);
    CHECK(other.magic.applied == std::vector{paralysis});
    CHECK(home.magic.applied == std::vector{fire});
    CHECK(other.game.SpellCounts().refused == 1);
}

TEST_CASE_METHOD(FightGames, "A dead host cannot become another player's thrall",
                 "[magic][reanimate][death][req:party/between-players:R1][req:features/magic:R2]")
{
    home.actors.player = Dressed(first);
    home.life.Die();
    Frames(8);
    REQUIRE(guest.actors.actors.at(first.actor).state.dead);
    // Even a stale or unfiltered request for a host-owned corpse stops before native AddTarget.
    const SpellLanding raise{second, first, 0x16c3f, 0x16c3d, 0, 75, 1, {}, 1, false, false, LandingKind::Raise};
    const auto rejected = host.SpellCounts().rejected;
    guest.magic.input->Post(raise);
    Frames(8);
    CHECK(host.SpellCounts().rejected == rejected + 1);
    CHECK(home.magic.attempts.empty());
    CHECK(guest.actors.actors.at(first.actor).state.dead);
}

TEST_CASE_METHOD(FightGames, "Flames uses its own caster's ranks on the first tick, across a join and after a reset",
                 "[magic][perks][join][req:features/magic:R1][req:party/who-the-player-is:R4]")
{
    AuraState caster{second};
    auto& training = caster.training.emplace();
    auto report = Dressed(second);
    report.state.level = 53;
    guest.game.Actors().Report(report);
    for (size_t i = 0; i < training.skills.size(); ++i)
    {
        const auto base = 21.f + static_cast<float>(i);
        training.skills[i] = {base, 2, 4};
    }
    training.perks = {{0x581e7, 2}, {0xfe035123, 3}};
    // A scripted perk change need not have raised an effect callback.
    guest.magic.local[second.actor] = caster;
    guest.magic.input->Post(flames);
    guest.magic.input->Post(fire);
    Frames(8);
    REQUIRE(home.magic.applied == std::vector{fire});
    CHECK(home.magic.ranks == std::vector{training.perks});
    for (unsigned i = 0; i < 8; ++i)
        guest.magic.input->Post(fire);
    caster.invisibility = 1.f;
    guest.magic.Set(caster);
    Frames(25);
    CHECK(home.magic.applied.size() == 9);
    CHECK(host.SpellCounts().trained == 1);
    CHECK(home.magic.perkWrites == 1);
    CHECK(home.magic.skillWrites == 1);
    home.magic.trained.erase(second.actor); // A fresh process, with the same actor and life.
    Frames(14);
    CHECK(host.SpellCounts().trained == 2);
    CHECK(home.magic.perkWrites == 2);
    CHECK(home.magic.skillWrites == 2);
    CHECK_FALSE(home.magic.shown.contains(first.actor));
    JoinThird();
    for (const auto* side : {&home, &other})
    {
        CHECK(side->actors.actors.at(second.actor).state.level == 53);
        CHECK(side->magic.shown.at(second.actor).training == caster.training);
    }
    CHECK(other.magic.casts == std::vector{flames});
    CHECK(other.magic.applied.empty());

    auto hit = fire;
    hit.target = third;
    training.skills[8].temporary = 59.f; // Lockpicking
    training.skills[11].temporary = 38.f; // Speech
    guest.magic.Set(caster);
    Frames(8);
    CHECK(home.magic.skillWrites == 3);
    CHECK(home.magic.perkWrites == 2);
    training.perks = {{0xfe035123, 1}};
    guest.magic.local[second.actor] = caster;
    guest.magic.input->Post(hit);
    Frames(8);
    REQUIRE(other.magic.ranks == std::vector{training.perks});
    CHECK(other.magic.shown.at(second.actor).training == caster.training);
    training.perks.clear();
    guest.magic.local[second.actor] = caster;
    guest.magic.input->Post(hit);
    Frames(8);
    REQUIRE(other.magic.ranks.size() == 2);
    CHECK(other.magic.ranks.back().empty());
    CHECK(home.magic.skillWrites == 3);
    CHECK(home.magic.perkWrites == 4);
    CHECK(home.magic.shown.at(second.actor).training == caster.training);
    CHECK(guest.magic.ranks.empty());
}
TEST_CASE_METHOD(FightGames, "A skill update while an earlier perk update is waiting preserves both",
                 "[magic][perks][req:features/magic:R1]")
{
    AuraState caster{second};
    auto& training = caster.training.emplace();
    guest.magic.Set(caster);
    Frames(8);
    home.magic.waiting = true;
    training.perks = {{259, 1}};
    guest.magic.Set(caster);
    Frames(6);
    training.skills[9].base = 78.f; // Sneak
    guest.magic.Set(caster);
    guest.magic.input->Post(fire);
    Frames(5);
    REQUIRE(home.magic.attempts.empty());
    home.magic.waiting = false;
    Frames(12);
    REQUIRE(home.magic.ranks == std::vector{training.perks});
    CHECK(home.magic.shown.at(second.actor).training == caster.training);
    CHECK(home.magic.perkWrites == 2);
    CHECK(home.magic.skillWrites == 2);
}
TEST_CASE_METHOD(FightGames, "A bad perk does not silence the caster or make a stream retrain it",
                 "[magic][perks][req:features/magic:R1]")
{
    AuraState state{second};
    state.training.emplace().perks = {{0, 1}, {0xff000123, 1}, {21, 0}, {22, 1}, {23, 2}};
    home.magic.missingPerk = 22;
    guest.magic.Set(state);
    guest.magic.input->Post(fire);
    Frames(8);
    guest.magic.input->Post(fire);
    Frames(25);
    CHECK(home.magic.applied == std::vector{fire, fire});
    CHECK(home.magic.ranks == std::vector<PerkRanks>{{{23, 2}}, {{23, 2}}});
    CHECK(host.SpellCounts().trained == 1);
    CHECK(host.SpellCounts().skippedPerks == 4);
    CHECK(host.SpellCounts().expired == 0);
    host.Leave(ben);
    guests.clear();
    Frames();
    CHECK_FALSE(home.magic.trained.contains(second.actor));
}
TEST_CASE_METHOD(FightGames, "A guest hit perk lands once alongside the physical strike and never from the copy",
                 "[magic][perks][combat][req:features/magic:R1][req:general/once:R1]")
{
    AuraState state{second};
    state.training.emplace().perks = {{0xfe003492, 1}};
    guest.magic.Set(state);
    Frames(8);
    const SpellLanding bleed{.caster = second, .target = guard, .spell = 0xfe004574, .kind = LandingKind::HitSpell};
    home.magic.hitSpells[bleed.spell] = 0xfe003492;
    // DealDamage on the attacker's game runs its perk entry and ProcessHit.
    REQUIRE(CombatCallbacks::Route(CombatSide::Here, CombatSide::NpcCopy, false) == HitRoute::Relay);
    guest.StrikeAt(guard, 12.f);
    REQUIRE(MagicCallbacks::Landing({SpellSide::Player, SpellSide::NpcCopy, false, true, false, false, bleed.kind}) ==
            SpellLandingStep::AskOwner);
    guest.magic.input->Post(bleed);
    // Neither a replayed swing nor a nested native add by the copy can produce a second proc.
    CHECK(CombatCallbacks::Route(CombatSide::OtherPlayer, CombatSide::Npc, false) == HitRoute::Ignore);
    CHECK(MagicCallbacks::Landing({SpellSide::OtherPlayer, SpellSide::Npc, false, false, false, false, bleed.kind}) ==
          SpellLandingStep::Ignore);
    Frames(12);
    CHECK(home.native.hits.size() == 1);
    CHECK(home.native.health.at(guard.actor) == 168.f);
    CHECK(home.magic.applied == std::vector{bleed});
    CHECK(home.magic.ranks == std::vector{state.training->perks});
    CHECK(host.SpellCounts().applied == 1);
    CHECK(guest.magic.attempts.empty());

    auto unrelated = bleed;
    ++unrelated.spell;
    guest.magic.input->Post(unrelated);
    Frames(8);
    CHECK(host.SpellCounts().refused == 1);
    CHECK(home.magic.applied == std::vector{bleed});
}
TEST_CASE_METHOD(FightGames, "An NPC hit perk runs on the struck guest and only the resulting effect is shared",
                 "[magic][perks][combat][req:features/magic:R1][req:general/own-game-first:R3]")
{
    REQUIRE(guest.actors.actors.contains(guard.actor));
    const auto hit = LandingKind::HitSpell;
    CHECK(CombatCallbacks::Route(CombatSide::Npc, CombatSide::OtherPlayer, false) == HitRoute::Ignore);
    CHECK(MagicCallbacks::Landing({SpellSide::Npc, SpellSide::OtherPlayer, false, false, false, false, hit}) ==
          SpellLandingStep::Ignore);
    REQUIRE(CombatCallbacks::Route(CombatSide::NpcCopy, CombatSide::Here, false) == HitRoute::Native);
    REQUIRE(MagicCallbacks::Landing({SpellSide::NpcCopy, SpellSide::Player, false, true, false, false, hit}) ==
            SpellLandingStep::Native);
    // 38766 now uses the victim's caster. A copy's ordinary NPC base supplied the entry.
    REQUIRE(MagicCallbacks::Landing({SpellSide::Player, SpellSide::Player, true, true}) == SpellLandingStep::Native);
    const AuraState bleed{second, {}, false, {{0x402, 0x403}}};
    guest.magic.Set(bleed);
    Frames(8);
    CHECK(home.magic.known.at(second.actor) == bleed);
    CHECK(home.magic.attempts.empty());
    CHECK(guest.magic.attempts.empty());
    CHECK_FALSE(guest.magic.trained.contains(guard.actor));
}
TEST_CASE_METHOD(FightGames, "Two enchantments on the same weapon and its brewed poison land by ordered recipe",
                 "[magic][enchant][poison][req:features/magic:R1]")
{
    auto blade = fire;
    blade.spell = 0;
    blade.entry = 1;
    blade.crafted = SpellRecipe{RecipeKind::Weapon, {{ItemId{0xabcdef}, 6, 0, 2, 1},
                                                   {ItemId{blade.effect}, 15, 0, 4, 5}}};
    auto stronger = blade;
    stronger.crafted->effects[1].magnitude = 24;
    auto poison = blade;
    poison.crafted->kind = RecipeKind::Poison;
    poison.crafted->effects[1].duration = 32;
    // 38748 passes the weapon as source for both enchantment and poison.
    guest.magic.input->Unsupported();
    guest.magic.input->Post(blade);
    guest.magic.input->Post(stronger);
    guest.magic.input->Post(poison);
    Frames(9);
    CHECK(home.magic.applied == std::vector{blade, stronger, poison});
    CHECK(guest.game.SpellCounts().unsupported == 1);
    CHECK(host.SpellCounts().applied == 3);
    CHECK(guest.magic.attempts.empty());
    JoinThird();
    CHECK(other.magic.attempts.empty());
    poison.target = third;
    poison.source = 0;
    poison.sourceIsSpell = true;
    guest.magic.input->Post(poison);
    Frames(8);
    CHECK(other.magic.applied == std::vector{poison});
    CHECK(home.magic.attempts.size() == 3);
}
TEST_CASE_METHOD(FightGames, "A landing awaiting a reference expires and cannot transfer to the next life",
                 "[magic][req:general/once:R3][req:general/once:R4]")
{
    home.magic.outcome = SpellResult::Missing;
    guest.magic.input->Post(fire);
    Frames(7);
    REQUIRE_FALSE(home.magic.attempts.empty());
    SECTION("The target retires")
    {
        host.Actors().RetireNpc(guard);
        host.Actors().Report(Dressed({guard.actor, LifeId{44}}));
        Frames();
        CHECK(host.SpellCounts().stale == 1);
    }
    SECTION("The target never became available")
    {
        Frames(30);
        CHECK(host.SpellCounts().expired == 1);
    }
    home.magic.outcome = SpellResult::Applied;
    Frames();
    CHECK(home.magic.applied.empty());
}
TEST_CASE_METHOD(FightGames, "A guest's familiar serves that caster through death, then leaves with the player",
                 "[magic][summon][join][req:features/magic:R2][req:party/each-players-own:R7]")
{
    const SpellLanding summon{second, second, 0x640b6, 0x64bcd, 0, 1, 1, {10, 20, 30},
                              1, false, false, LandingKind::Summon};
    const AuraState command{familiar, second};
    home.magic.onApply = [&](const SpellLanding& aSpell) {
        REQUIRE(aSpell == summon);
        host.Actors().Report(Dressed(familiar));
        home.magic.Set(command);
    };
    home.life.onDismiss = [&](ActorLife aBody) {
        if (aBody != second)
            return;
        CHECK(home.actors.actors.contains(second.actor));
        host.Actors().RetireNpc(familiar);
    };
    guest.magic.input->Post(summon);
    Frames(16);
    REQUIRE(home.magic.applied == std::vector{summon});
    CHECK(guest.magic.applied.empty());
    CHECK(guest.magic.shown.at(familiar.actor) == command);
    JoinThird();
    CHECK(other.magic.shown.at(familiar.actor) == command);
    CHECK(other.magic.applied.empty());
    guest.magic.input->Post(flames);
    Frames(6);
    host.SetPlayer(ben, {second, false});
    Frames(8);
    CHECK(home.life.dismissed.empty());
    CHECK(home.magic.stops == std::vector{flames});
    CHECK(other.actors.actors.contains(familiar.actor));
    host.Leave(ben);
    guests = {&other};
    Frames(12);
    home.life.onDismiss = {};
    CHECK(home.life.dismissed == std::vector{second});
    CHECK_FALSE(other.actors.actors.contains(familiar.actor));
}
TEST_CASE_METHOD(FightGames, "The same servant can follow the returning caster's new life without another summon",
                 "[magic][summon][req:features/magic:R2]")
{
    host.Actors().Report(Dressed(familiar));
    Frames(8);
    home.magic.Set({familiar, second});
    Frames(9);
    REQUIRE(guest.magic.shown.at(familiar.actor).commander == second);
    host.SetPlayer(ben, {second, false});
    Frames();
    const ActorLife back{second.actor, LifeId{93}};
    host.SetPlayer(ben, {back});
    guest.game.Actors().Report(Dressed(back));
    Frames(10);
    home.magic.Set({familiar, back});
    Frames(10);
    CHECK(guest.magic.shown.at(familiar.actor).commander == back);
    CHECK(home.life.dismissed.empty());
    CHECK(home.magic.applied.empty());
    host.Leave(ben);
    guests.clear();
    Frames();
    CHECK(home.life.dismissed == std::vector{back});
}
TEST_CASE_METHOD(FightGames, "A guest raises a dead NPC and its glow follows the new life, separately from its holder",
                 "[magic][reanimate][req:features/magic:R2]")
{
    auto dead = Dressed(guard);
    dead.state.dead = true;
    dead.state.health.current = 0;
    host.Actors().Report(dead);
    Frames(8);
    const SpellLanding raise{second, guard, 0x16c3f, 0x16c3d, 0, 75, 1, {}, 1, false, false, LandingKind::Raise};
    guest.magic.input->Post(raise);
    Frames(6);
    REQUIRE(home.magic.applied == std::vector{raise});
    const ActorLife raised{guard.actor, LifeId{47}};
    host.Actors().RetireNpc(guard);
    auto living = Dressed(raised);
    living.state.raised = true;
    host.Actors().Report(living);
    Frames(10);
    const AuraState glow{raised, second, true, {}, {raise.effect}};
    guest.magic.waiting = true;
    home.magic.Set(glow);
    Frames();
    CHECK(guest.magic.known.at(raised.actor) == glow);
    guest.magic.waiting = false;
    Frames(15);
    CHECK(guest.magic.shown.at(raised.actor) == glow);
    CHECK(guest.actors.actors.at(raised.actor).state.raised);
    CHECK_FALSE(guest.magic.shown.contains(second.actor));
    dead.body = raised;
    host.Actors().Report(dead);
    Frames(8);
    CHECK_FALSE(guest.magic.known.at(raised.actor).raised);
    host.Actors().RetireNpc(raised);
    Frames(8);
    CHECK(guest.magic.shown.at(raised.actor).drawn.empty());
    CHECK_FALSE(guest.magic.known.contains(raised.actor));
}
TEST_CASE_METHOD(FightGames,
                 "A guest's RemoteCast uses its blamed actor while unowned trap jets come only from the host",
                 "[magic][req:features/magic:R3][req:general/once:R1]")
{
    SpellFlight bolt{.shooter = second,
                     .projectile = 0xe4cb5,
                     .world = 0x3c,
                     .spell = 0xe4cb7,
                     .origin = {1, 2, 3},
                     .angles = {4, 5, 6},
                     .hand = 3,
                     .area = 5,
                     .power = .8f,
                     .scale = 2,
                     .autoAim = true,
                     .remote = true};
    auto modded = bolt;
    modded.projectile = 0xfe056778;
    modded.spell = 0xfe056799;
    auto puff = bolt;
    puff.shooter = {};
    puff.remote = false;
    puff.object = 0x444;
    puff.spell = 0x12fcd;
    puff.projectile = 0x12345;
    guest.magic.input->Post(bolt);
    guest.magic.input->Post(modded);
    guest.magic.input->Post(puff);
    home.magic.input->Post(puff);
    home.magic.input->Post(puff);
    Frames(9);
    CHECK(home.magic.applied.empty());
    CHECK(home.magic.launches == std::vector{bolt, modded});
    CHECK(guest.magic.launches == std::vector{puff, puff});
    CHECK(guest.magic.applied.empty());
    JoinThird();
    CHECK(other.magic.launches.empty());
    CHECK(other.magic.applied.empty());
}

TEST_CASE_METHOD(FightGames, "Each actor launch keeps its native aim and source without echo or catch-up",
                 "[magic][join][req:general/once:R1][req:features/magic:R1][req:general/same-on-every-game:R1]")
{
    const SpellFlight arrow{.shooter = second,
                            .projectile = 0x106f0,
                            .cell = 0x124,
                            .weapon = 0x13985,
                            .ammo = 0x1397d,
                            .origin = {1.25f, -50.5f, 12.f},
                            .angles = {-1, .25f, .75f},
                            .hand = 1,
                            .power = .875f,
                            .scale = 1.f,
                            .alwaysHit = true,
                            .noDamageOutsideCombat = true,
                            .autoAim = true,
                            .flag2 = true};
    const SpellFlight bolt{.shooter = guard,
                           .projectile = 0x10081,
                           .cell = 0x124,
                           .spell = 0x12fd0,
                           .origin = {-22, 18, 6},
                           .angles = {1, 2, 3},
                           .hand = 0,
                           .area = 16,
                           .power = 1.f,
                           .scale = 2.f,
                           .cone = true,
                           .flag1 = true};
    auto firebolt = bolt;
    firebolt.shooter = second;
    firebolt.spell = 0x1c789;
    firebolt.projectile = 0x10fbed;
    guest.magic.input->Post(arrow);
    guest.magic.input->Post(firebolt);
    home.magic.input->Post(bolt);
    Frames(9);
    CHECK(home.magic.launches == std::vector{arrow, firebolt});
    CHECK(guest.magic.launches == std::vector{bolt});
    JoinThird();
    CHECK(other.magic.launches.empty());
    CHECK(other.magic.casts.empty());
}

TEST_CASE_METHOD(FightGames, "World teardown stops live hands and summons once and never resolves a replaced world",
                 "[magic][summon][req:features/magic:R2][req:general/once:R3]")
{
    guest.magic.input->Post(flames);
    Frames(8);
    REQUIRE(home.magic.Casting(flames));
    SECTION("The host ends the session")
    {
        static_cast<void>(host.ReleaseWorld());
        static_cast<void>(host.ReleaseWorld());
        CHECK(home.magic.stops == std::vector{flames});
        CHECK(home.life.dismissed == std::vector{second});
    }
    SECTION("References already belong to the next world")
    {
        host.AbandonWorld();
        static_cast<void>(host.ReleaseWorld());
        CHECK(home.magic.stops.empty());
        CHECK(home.life.dismissed.empty());
    }
    CHECK_FALSE(home.magic.input);
}

TEST_CASE_METHOD(FightGames, "Only the caster learns from an effective heal on another player",
                 "[magic][friendly-fire][healing][req:party/between-players:R3][req:general/once:R1]")
{
    JoinThird();
    const bool hosting = GENERATE(false, true);
    auto& caster = hosting ? home : guest;
    const auto& bystander = hosting ? guest : home;
    const SpellLanding heal{caster.body, third, 0x12fcc, 0x1cea4, 1, 18.f};
    const HealUse use{caster.body, third, heal.spell, heal.effect, heal.entry, .25f};
    other.magic.onApply = [&](const SpellLanding&) {
        // The effect used a quarter of its potential on the recipient's actual health deficit.
        other.magic.input->Post(use);
    };
    caster.magic.input->Post(heal);
    Frames(12);
    REQUIRE(other.magic.applied == std::vector{heal});
    REQUIRE(caster.magic.practice.size() == 1);
    CHECK(caster.magic.practice.front().scale == .25f);
    CHECK(caster.magic.practice.front().spell == heal.spell);
    CHECK(other.magic.practice.empty());
    CHECK(bystander.magic.practice.empty());

    // A second callback cannot spend the same hit, and a bystander cannot confirm a new one.
    other.magic.input->Post(use);
    Frames(8);
    CHECK(caster.magic.practice.size() == 1);
    other.magic.onApply = {};
    caster.magic.input->Post(heal);
    Frames(7);
    bystander.magic.input->Post(use);
    Frames(7);
    CHECK(caster.magic.practice.size() == 1);
    host.Leave(cy);
    Frames(7);
    CHECK(caster.magic.practice.size() == 1);
}

TEST_CASE_METHOD(FightGames, "A missing, late, or unrelated heal cannot award practice",
                 "[magic][healing][req:party/between-players:R3]")
{
    const SpellLanding heal{second, first, 0x12fcc, 0x1cea4, 1, 18.f};
    HealUse use{second, first, heal.spell, heal.effect, heal.entry, .5f};
    home.magic.input->Post(use);
    Frames(7);
    CHECK(guest.magic.practice.empty());
    guest.magic.input->Post(heal);
    Frames(7);
    REQUIRE(home.magic.applied == std::vector{heal});
    SECTION("Full health")
    {
        use.scale = 0;
    }
    SECTION("Same spell but another effect")
    {
        ++use.entry;
    }
    SECTION("The old landing expired")
    {
        now += 6000;
    }
    SECTION("The caster died")
    {
        host.SetPlayer(ben, {second, false});
    }
    home.magic.input->Post(use);
    Frames(7);
    CHECK(guest.magic.practice.empty());
}

TEST_CASE_METHOD(FightGames, "A copy knows the spells on its player's base, which its own base lacks",
                 "[magic][copies][req:party/who-the-player-is:R4]")
{
    // A new Khajiit (journey-first-session, 2026-12-17): Flames and Healing on its base, one learned spell added.
    constexpr uint32_t kFlames = 0x12fcd, kHealing = 0x12fcc, kBolt = 0x12fd0;
    AuraState owner{second};
    owner.training.emplace().spells = {kBolt};
    guest.magic.baseSpells = {kFlames, kHealing, kBolt};
    guest.magic.local[second.actor] = owner;
    Frames(10);
    JoinThird();
    for (const auto* side : {&home, &other})
        CHECK(side->magic.learned.at(second.actor) == std::vector<uint32_t>{kBolt, kFlames, kHealing});
}

TEST_CASE_METHOD(FightGames, "Copies know the player's Speech, perks and learned spells without casting abilities",
                 "[perks][values][magic][req:party/who-the-player-is:R4][req:general/arriving-later:R1]")
{
    constexpr uint32_t kBolt = 0x12fd0, kLight = 0x43323;
    AuraState owner{second};
    auto& training = owner.training.emplace();
    training.skills[11] = {60, 0, 2}; // fortified Speech
    training.perks = {{0x581e7, 1}};
    training.spells = {kBolt};
    guest.magic.local[second.actor] = owner;
    Frames(10);
    JoinThird();

    const auto check = [&] {
        for (const auto* side : {&home, &other})
        {
            CHECK(side->magic.trained.at(second.actor) == training.perks);
            CHECK(side->magic.learned.at(second.actor) == training.spells);
            CHECK(side->magic.skills.at(second.actor)[11].Current() == 62);
            CHECK(side->magic.casts.empty());
            CHECK(side->magic.applied.empty());
            CHECK_FALSE(side->magic.learned.contains(side->body.actor));
        }
        CHECK(guest.magic.trained.empty());
        CHECK(guest.magic.learned.empty());
    };
    check();
    training.spells.push_back(kLight);
    guest.magic.Set(owner);
    Frames();
    check();
    CHECK(home.magic.perkWrites == 1);
    CHECK(home.magic.skillWrites == 1);
    training.perks.begin()->second = 2;
    training.spells.erase(training.spells.begin());
    guest.magic.Set(owner);
    Frames();
    check();
    // RemovePerk completes after its event. No further callback marks the changed list.
    guest.magic.input->Changed(second);
    Frames(1);
    training.perks.clear();
    guest.magic.local[second.actor] = owner;
    Frames(12);
    check();
    CHECK(home.magic.spellWrites == 3);
    CHECK(other.magic.spellWrites == 3);
}

TEST_CASE_METHOD(FightGames, "A late fortify Speech effect reconciles the skill without reinstalling perks or spells",
                 "[perks][values][req:party/who-the-player-is:R4][req:general/same-on-every-game:R4]")
{
    AuraState owner{second};
    auto& training = owner.training.emplace();
    training.skills[11] = {60, 3, 15, -4};
    training.perks = {{0x581e7, 1}};
    training.spells = {0x12fd0};
    guest.magic.Set(owner);
    Frames(8);
    auto& speech = home.magic.skills.at(second.actor)[11];
    REQUIRE(speech.Current() == 74);
    speech.temporary += 15;
    home.actors.changed.copies[second.actor].set(17);
    Frames(2);
    CHECK(speech == training.skills[11]);
    Frames(20);
    CHECK(home.magic.skillWrites == 2);
    CHECK(home.magic.spellWrites == 1);
    CHECK(home.magic.perkWrites == 1);
    CHECK(guest.magic.skills.empty());
}

TEST_CASE_METHOD(FightGames, "Storm bolts cast from objects on either game fly once alongside a dart and firebolt",
                 "[magic][combat][req:features/magic:E3][req:general/once:R1]")
{
    SpellFlight storm{.projectile = 0xe4cb5, .world = 0x3c, .spell = 0xe4cb7, .origin = {10, 20, 3600},
                      .power = 1, .scale = 1};
    auto sky = storm;
    sky.scripted = true;
    sky.origin = {-30, 5, 3600};
    auto dart = storm;
    dart.spell = 0;
    dart.projectile = 0x10fbed;
    auto bolt = dart;
    bolt.spell = 0x1c789;
    home.magic.exploding.insert(bolt.projectile);
    guest.magic.exploding.insert(bolt.projectile);
    auto repeat = storm;
    repeat.origin = {50, 50, 3600};

    REQUIRE(MagicCallbacks::Shot(SpellSide::World, false, true, false, true) == ShotStep::Visual);
    home.magic.input->Post(storm);
    guest.magic.input->Post(sky);
    Frames();
    home.magic.input->Post(dart);
    home.magic.input->Post(bolt);
    home.magic.input->Post(repeat);
    guest.magic.input->Post(dart); // No guest authority over the host's ordinary darts.
    auto explosive = bolt;
    explosive.scripted = true;
    guest.magic.input->Post(explosive); // Even without a caster this base would deal damage.
    Frames(8);
    CHECK(home.magic.launches == std::vector{sky});
    CHECK(guest.magic.launches == std::vector{storm, dart, bolt, repeat});
    CHECK(guest.magic.applied.empty());
    CHECK(home.magic.applied.empty());
}

TEST_CASE_METHOD(FightGames, "A trap's scripted Rattles checks both entries on the guest just as on the host",
                 "[magic][stamina][req:features/magic:R1][req:features/magic:E1]")
{
    const bool survival = GENERATE(false, true);
    constexpr uint32_t plain = 0x10a255, alternate = 0xfe001981;
    const auto chosen = survival ? alternate : plain;
    const auto accepts = [chosen](const SpellLanding& aEffect) { return aEffect.effect == chosen; };
    home.magic.conditions = guest.magic.conditions = accepts;
    REQUIRE(MagicCallbacks::Landing({.from = SpellSide::World, .to = SpellSide::OtherPlayer, .direct = true}) ==
            SpellLandingStep::AskOwner);
    for (const auto id : {survival ? plain : alternate, chosen})
    {
        SpellLanding entry{{}, first, 0x10a24e, id, static_cast<uint16_t>(id == alternate), 2.5f};
        entry.object = 0x10a250;
        home.magic.Apply(entry);
        guest.magic.input->Post(entry); // Forged reverse path is rejected.
        entry.target = second;
        home.magic.input->Post(entry);
    }
    Frames(10);
    REQUIRE(home.magic.attempts.size() == 2);
    REQUIRE(guest.magic.attempts.size() == 2);
    for (const auto* side : {&home, &guest})
    {
        REQUIRE(side->magic.applied.size() == 1);
        CHECK(side->magic.applied[0].effect == chosen);
        CHECK(side->magic.applied[0].target == side->body);
        CHECK(side->magic.applied[0].object == 0x10a250);
    }
    CHECK(guest.game.SpellCounts().refused == 1);
}

TEST_CASE_METHOD(FightGames,
                 "A host script spell cast by a guest copy on itself or by a host NPC lands once on the guest",
                 "[magic][req:features/magic:E1]")
{
    REQUIRE(MagicCallbacks::Landing({.from = SpellSide::OtherPlayer, .to = SpellSide::OtherPlayer, .same = true,
                                     .direct = true}) == SpellLandingStep::AskOwner);
    REQUIRE(MagicCallbacks::Landing({.from = SpellSide::OtherPlayer, .to = SpellSide::OtherPlayer, .same = true,
                                     .direct = false}) == SpellLandingStep::Ignore);
    REQUIRE(MagicCallbacks::Landing({.from = SpellSide::Npc, .to = SpellSide::OtherPlayer, .direct = true}) ==
            SpellLandingStep::AskOwner);
    REQUIRE(MagicCallbacks::Landing({.from = SpellSide::Npc, .to = SpellSide::OtherPlayer, .direct = false}) ==
            SpellLandingStep::Ignore);

    const SpellLanding charity{second, second, 0xeef58, 0xd6947, 0, 10.f};
    guest.magic.input->Post(charity); // Forged guest self-cast is rejected.
    Frames(6);
    CHECK(host.SpellCounts().rejected == 1);
    CHECK(home.magic.applied.empty());
    CHECK(guest.magic.applied.empty());

    home.magic.input->Post(charity);
    const SpellLanding npcBlessing{guard, second, 0xeef58, 0xd6947, 0, 10.f};
    home.magic.input->Post(npcBlessing);
    Frames(10);
    CHECK(home.magic.applied.empty());
    REQUIRE(guest.magic.applied.size() == 2);
    CHECK(guest.magic.applied[0] == charity);
    CHECK(guest.magic.applied[1] == npcBlessing);
}

TEST_CASE_METHOD(FightGames, "The struck player checks a dual-only entry separately from the plain one",
                 "[magic][req:features/magic:E1]")
{
    const bool dual = GENERATE(false, true);
    guest.magic.conditions = [](const SpellLanding& aEffect) { return aEffect.entry != 0 || aEffect.dual; };
    SpellLanding gated{first, second, 0x5ad5c, 0x124, 0, 10};
    gated.dual = dual;
    auto plain = gated;
    plain.entry = 1;
    plain.effect = 0x125;
    home.magic.input->Post(gated);
    home.magic.input->Post(plain);
    Frames(8);
    CHECK(guest.magic.attempts == std::vector{gated, plain});
    CHECK(guest.magic.applied == (dual ? std::vector{gated, plain} : std::vector{plain}));
    CHECK(home.magic.attempts.empty());
}

TEST_CASE_METHOD(FightGames, "A familiar recast replaces one commanded actor without spawning a guest original",
                 "[magic][summon][req:features/magic:R2][req:general/once:R1]")
{
    const SpellLanding spell{second, second, 0x640b6, 0x64bcd, 0, 1, 1, {}, 1, false, false, LandingKind::Summon};
    const ActorLife replacement{SubjectId{0x8100011223344557}, LifeId{74}};
    REQUIRE(MagicCallbacks::Landing({SpellSide::Player, SpellSide::Player, true, true, false, false, spell.kind}) ==
            SpellLandingStep::ShareSuccess);
    std::optional<ActorLife> servant;
    home.magic.onApply = [&](const SpellLanding& aSpell) {
        REQUIRE(aSpell == spell);
        // Skyrim's one-summon limit takes effect on the host's successful add.
        if (servant)
        {
            host.Actors().RetireNpc(*servant);
            home.magic.local.erase(servant->actor);
        }
        servant = servant ? replacement : familiar;
        host.Actors().Report(Dressed(*servant));
        home.magic.Set({*servant, second});
    };
    for (const auto expected : {familiar, replacement})
    {
        guest.magic.input->Post(spell);
        Frames(16);
        REQUIRE(servant == expected);
        CHECK(home.magic.local.at(expected.actor).commander == second);
        CHECK(guest.magic.shown.at(expected.actor).commander == second);
        CHECK(guest.actors.actors.at(expected.actor).key.body == expected);
        CHECK(guest.magic.applied.empty());
    }
    CHECK(home.magic.applied == std::vector{spell, spell});
    CHECK_FALSE(guest.actors.actors.contains(familiar.actor));
    CHECK_FALSE(guest.magic.known.contains(familiar.actor));
}

TEST_CASE_METHOD(FightGames, "A burning NPC waits for its model and changes commander live after spawn",
                 "[magic][summon][req:features/magic:R1][req:features/magic:R2][req:general/arriving-later:R1]")
{
    auto& copy = guest.actors.actors.at(guard.actor);
    const auto key = copy.key;
    copy.key.model = 0;
    guest.actors.changes.push_back({key, copy.key});
    Frames();
    AuraState flamesOnGuard{guard, {}, false, {{0x12fcd, 0x13ca9}}, {0x13ca9}};
    home.magic.Set(flamesOnGuard);
    Frames();
    CHECK(guest.magic.known.at(guard.actor) == flamesOnGuard);
    CHECK_FALSE(guest.magic.shown.contains(guard.actor));
    const auto missing = copy.key;
    guest.actors.Rebuild(guard.actor);
    guest.actors.changes.push_back({missing, copy.key});
    Frames(14);
    CHECK(guest.magic.shown.at(guard.actor) == flamesOnGuard);
    JoinThird();
    CHECK(other.magic.shown.at(guard.actor) == flamesOnGuard);
    for (const auto commander : {second, ActorLife{}, first})
    {
        flamesOnGuard.commander = commander;
        home.magic.Set(flamesOnGuard);
        Frames();
        CHECK(guest.magic.shown.at(guard.actor) == flamesOnGuard);
        CHECK(other.magic.shown.at(guard.actor) == flamesOnGuard);
    }
    home.magic.Set({guard});
    Frames();
    CHECK(guest.magic.shown.at(guard.actor).drawn.empty());
    CHECK(other.magic.shown.at(guard.actor).commander == ActorLife{});
}

TEST_CASE_METHOD(FightGames, "A vanished instant effect and a lasting blessing each flash once without held art",
                 "[magic][instant-visuals][req:general/once:R1]")
{
    const bool instant = GENERATE(true, false);
    const EffectBurst flash{guard, instant ? 0x41819u : 0xeef59u};
    REQUIRE(MagicCallbacks::Flash(true, false, instant, instant ? 0.f : 60.f, true));
    if (!instant)
        home.magic.Set({guard, {}, false, {{0xeef58, flash.effect}}});
    home.magic.input->Post(flash);
    Frames(25);
    CHECK(guest.magic.bursts == std::vector{flash});
    CHECK(home.magic.bursts.empty());
    JoinThird();
    CHECK(other.magic.bursts.empty());
    for (const auto* side : {&guest, &other})
    {
        if (instant)
            CHECK_FALSE(side->magic.known.contains(guard.actor));
        else
        {
            const auto& effect = side->magic.shown.at(guard.actor);
            CHECK(effect.held == std::vector{HeldEffect{0xeef58, flash.effect}});
            CHECK(effect.drawn.empty());
        }
    }
    CHECK(guest.magic.bursts.size() == 1);
}

TEST_CASE_METHOD(FightGames, "One fire rune leaves one hazard on each game even after the cell attaches again",
                 "[traps][magic][objects][req:general/once:R1][req:features/world:E9]")
{
    const bool castHere = GENERATE(false, true);
    auto& caster = castHere ? home : guest;
    auto& watching = castHere ? guest : home;
    const SpellFlight rune{.shooter = caster.body, .projectile = 0x901, .cell = 0x12, .spell = 0x902,
                           .origin = {32, 15, 2}, .power = 1.f, .scale = 1.f};
    constexpr uint32_t hazard = 0x903;
    for (auto* side : {&home, &guest, &other})
        side->refs.hazards.insert(hazard);
    const auto explode = [&](Fighter& aGame, const SpellFlight& aFlight) {
        // Each local 43830 places its own fire through 13723, possibly with a different form number.
        auto& placed = aGame.refs.Put(aGame.refs.next++, ObjectKind::Hazard);
        placed.base = hazard;
        placed.state.pose.position = aFlight.origin;
        aGame.game.Objects().Inputs()->Created(placed.address, ObjectOrigin::Explosion);
        aGame.game.Objects().Appeared(placed.address.form);
    };
    watching.refs.next += 22;
    watching.magic.exploding.insert(rune.projectile);
    watching.magic.onLaunch = [&](const SpellFlight& aFlight) { explode(watching, aFlight); };
    caster.magic.input->Post(rune);
    explode(caster, rune);
    Frames();
    REQUIRE(caster.magic.launches.empty());
    REQUIRE(watching.magic.launches == std::vector{rune});
    watching.magic.onLaunch = {};
    for (auto* side : {&home, &guest})
    {
        REQUIRE(side->refs.objects.size() == 1);
        const auto& [form, localFire] = *side->refs.objects.begin();
        CHECK(localFire.base == hazard);
        CHECK(localFire.state.pose.position == rune.origin);
        side->game.Objects().Inputs()->Changed(form, ObjectMove | ObjectFlags);
        side->game.Objects().Appeared(form);
    }
    Frames();
    CHECK(host.CountObjects().records == 0);
    CHECK(guest.refs.births.empty());
    JoinThird();
    CHECK(other.magic.launches.empty());
    CHECK(other.refs.objects.empty());

    // A host script places the same base at the same spot with the guest's local fire number.
    REQUIRE(guest.refs.objects.size() == 1);
    const auto guestFire = guest.refs.objects.begin()->first;
    REQUIRE_FALSE(home.refs.objects.contains(guestFire));
    auto& placed = home.refs.Put(guestFire, ObjectKind::Hazard);
    placed.base = hazard;
    placed.state.pose.position = rune.origin;
    host.Objects().Inputs()->Created(placed.address);
    host.Objects().Appeared(placed.address.form);
    Frames();
    REQUIRE(guest.refs.births.size() == 1);
    REQUIRE(other.refs.births.size() == 1);
    CHECK(guest.refs.objects.size() == 2);
    CHECK(guest.refs.births.front() != guestFire);
    CHECK(guest.refs.At(guest.refs.births.front()).base == hazard);
    CHECK(guest.refs.At(guest.refs.births.front()).kind == ObjectKind::Hazard);
    placed.state.flags.disabled = true;
    host.Objects().Inputs()->Changed(placed.address.form, ObjectFlags);
    Frames();
    CHECK(guest.refs.At(guest.refs.births.front()).state.flags.disabled);
    CHECK_FALSE(guest.refs.At(guestFire).state.flags.disabled);
    CHECK(other.refs.At(other.refs.births.front()).state.flags.disabled);
}

TEST_CASE_METHOD(FightGames, "Copies keep distinct spells with the same effect in the owner's list order",
                 "[magic][effects][req:features/magic:R1][req:general/arriving-later:R1]")
{
    // The keyword visitor (34576) returns the first matching spell, even if its form number is higher.
    constexpr HeldEffect higher{0xb0002, 0x9f28f}, lower{0xa0001, 0x9f28f};
    guest.magic.Set({second, {}, false, {higher, lower}});
    Frames(8);
    JoinThird();
    for (const auto* side : {&home, &other})
        REQUIRE(side->magic.known.at(second.actor).held == std::vector{higher, lower});

    guest.magic.Set({second, {}, false, {lower, higher}});
    Frames(8);
    for (const auto* side : {&home, &other})
        CHECK(side->magic.known.at(second.actor).held == std::vector{lower, higher});
}

TEST_CASE_METHOD(FightGames, "A lingering dispelled effect keeps its list position but stops matching its spell",
                 "[magic][effects][req:features/magic:R1][req:general/arriving-later:R1]")
{
    constexpr HeldEffect active{0xb0002, 0x9f28f};
    constexpr HeldEffect dispelled{active.spell, active.effect, true};
    constexpr HeldEffect monitor{active.spell, 0x14b};
    guest.magic.Set({second, {}, false, {active, monitor}});
    Frames(8);
    REQUIRE(MagicCallbacks::SpellTarget(home.magic.known.at(second.actor), active.spell));

    guest.magic.Set({second, {}, false, {dispelled, monitor}});
    Frames(8);
    JoinThird();
    for (const auto* side : {&home, &other})
    {
        const auto& state = side->magic.known.at(second.actor);
        CHECK(state.held == std::vector{dispelled, monitor});
        CHECK_FALSE(MagicCallbacks::SpellTarget(state, active.spell));
    }

    // The owner's target pass unlinks both entries independently of a new spell or hit.
    guest.magic.Set({second});
    Frames(32);
    for (const auto* side : {&home, &other})
    {
        const auto& known = side->magic.known;
        CHECK((!known.contains(second.actor) || known.at(second.actor).held.empty()));
    }
}

TEST_CASE_METHOD(FightGames, "A guest judges fire and poison locally and its copy answers the host's effect checks",
                 "[traps][effects][req:features/magic:R1][req:general/own-game-first:R3]")
{
    constexpr HeldEffect burn{0x5a1a5, 0x5a1a6}, poison{0xa0370, 0x9f28f};
    const auto has = [](const Fighter& game, ActorLife body, HeldEffect effect) {
        const auto it = game.magic.known.find(body.actor);
        return it != game.magic.known.end() && it->second.body == body &&
               std::ranges::find(it->second.held, effect) != it->second.held.end();
    };
    CHECK_FALSE(has(home, second, poison));
    REQUIRE(MagicCallbacks::Landing({SpellSide::World, SpellSide::OtherPlayer}) == SpellLandingStep::Ignore);
    REQUIRE(MagicCallbacks::Landing({SpellSide::World, SpellSide::Player, false, true}) == SpellLandingStep::Native);
    // 43987 asks whether the target already holds this spell before a hazard casts again.
    AuraState effects{second};
    for (const auto effect : {burn, burn, poison, burn})
    {
        if (std::ranges::find(effects.held, effect) == effects.held.end())
            effects.held.push_back(effect);
        guest.magic.Set(effects);
        Frames(5);
    }
    REQUIRE(home.magic.known.at(second.actor).held == std::vector{burn, poison});
    CHECK(has(home, second, poison));
    CHECK(home.magic.applied.empty());
    CHECK(guest.magic.applied.empty());
    home.magic.Set({first, {}, false, {poison}});
    Frames(8);
    REQUIRE(has(guest, first, poison));
    JoinThird();
    CHECK(has(other, first, poison));
    CHECK(has(other, second, poison));
    CHECK(other.magic.applied.empty());
    guest.magic.Set({second});
    Frames(8);
    CHECK_FALSE(has(other, second, poison));
    CHECK_FALSE(has(home, second, poison));
    CHECK(has(other, first, poison));
}

TEST_CASE_METHOD(FightGames, "An object dart and every puff fly once while the struck guest judges impact",
                 "[traps][magic][req:general/once:R2][req:general/own-game-first:R3]")
{
    JoinThird();
    const SpellFlight dart{.object = 0x444, .projectile = 0x106f0, .cell = 0x124, .ammo = 0x1397d,
                           .origin = {10, 20, 30}, .power = 1, .scale = 1};
    auto jet = dart;
    jet.projectile = 0x12fcf;
    jet.ammo = 0;
    jet.spell = 0x12fcd;
    home.magic.input->Post(dart);
    for (int i = 0; i < 3; ++i)
        home.magic.input->Post(jet);
    Frames(9);
    CHECK(home.magic.launches.empty());
    for (const auto* observer : {&guest, &other})
        CHECK(observer->magic.launches == std::vector{dart, jet, jet, jet});

    REQUIRE(CombatCallbacks::Route(CombatSide::World, CombatSide::OtherPlayer, false) == HitRoute::Ignore);
    REQUIRE(CombatCallbacks::Route(CombatSide::World, CombatSide::Here, false) == HitRoute::Native);
    auto struck = Dressed(second);
    struck.state.health.current -= 9.f;
    guest.game.Actors().Report(struck);
    const HeldEffect poison{0xa0370, 0x9f28f};
    guest.magic.Set({second, {}, false, {poison}});
    Frames(12);
    CHECK(home.actors.actors.at(second.actor).state.health.current == 171.f);
    CHECK(other.actors.actors.at(second.actor).state.health.current == 171.f);
    CHECK(home.magic.known.at(second.actor).held == std::vector{poison});
    CHECK(guest.native.hits.empty());
    // Storm Call has the guest's own actor as blame. An unowned guest world launch cannot substitute for it.
    auto storm = jet;
    storm.object = 0;
    storm.shooter = second;
    storm.remote = true;
    guest.magic.input->Post(jet);
    guest.magic.input->Post(storm);
    Frames(8);
    CHECK(home.magic.launches == std::vector{storm});
    CHECK(guest.magic.launches.size() == 4);
    CHECK(other.magic.launches == std::vector{dart, jet, jet, jet, storm});
}

TEST_CASE_METHOD(FightGames, "Seven falling-body impacts on a copy do nothing before the player's own impact",
                 "[traps][impact][req:general/own-game-first:R3][req:general/once:R1]")
{
    guest.actors.player = Dressed(second);
    JoinThird();
    for (int i = 0; i < 7; ++i)
        home.native.BodyImpact(home.actors, second, 4.3f);
    Frames(8);
    REQUIRE(guest.actors.player->state.health.current == 180.f);
    REQUIRE(guest.native.hits.empty());
    REQUIRE(home.actors.actors.at(second.actor).state.health.current == 180.f);

    // The same rock meets all three controllers. Only the guest's own step costs health.
    for (auto* side : {&home, &other, &guest})
        side->native.BodyImpact(side->actors, second, 4.3f);
    CHECK(guest.actors.player->state.health.current == Approx(175.7f));
    CHECK(guest.native.impacts == std::vector{second});
    Frames(12);
    for (const auto* copy : {&home, &other})
    {
        CHECK(copy->native.impacts.empty());
        CHECK(copy->actors.actors.at(second.actor).state.health.current == Approx(175.7f));
    }
    CHECK(guest.actors.player->state.health.current == Approx(175.7f));
    CHECK(guest.native.hits.empty());
}

TEST_CASE_METHOD(FightGames, "A firebolt burns the other player once and the caster sees the owner's health",
                 "[magic][friendly-fire][req:party/between-players:R1][req:features/magic:R1]")
{
    const bool fromHost = GENERATE(false, true);
    auto& caster = fromHost ? home : guest;
    auto& victim = fromHost ? guest : home;
    victim.actors.player = Dressed(victim.body);
    victim.magic.outcome = SpellResult::Attacked;
    victim.magic.onApply = [&](const SpellLanding& hit) {
        victim.actors.player->state.health.current -= hit.magnitude;
    };
    const SpellLanding bolt{caster.body, victim.body, 0x1c789, 0x13ca9, 0, 40.f};
    caster.magic.input->Post(bolt);
    Frames(14);
    CHECK(victim.magic.applied == std::vector{bolt});
    CHECK(caster.magic.attempts.empty());
    CHECK(victim.native.reactions.empty());
    CHECK(victim.actors.player->state.health.current == 140);
    CHECK(caster.actors.actors.at(victim.body.actor).state.health.current == 140);
}

TEST_CASE_METHOD(FightGames, "A werewolf's howl follows its script after each race switch on the same copy",
                 "[copies][copy-looks][magic][req:features/actors:E16][req:general/same-on-every-game:R4]")
{
    constexpr uint32_t howl = 0xcf790;
    auto owner = Dressed(second);
    const auto& copy = home.actors.actors.at(second.actor);
    const auto registration = copy.key.registration;
    AuraState caster{second};
    auto& training = caster.training.emplace();
    training.skills[11].base = 65.f; // Speech
    training.shouts = {0x13e07};
    guest.magic.Set(caster);
    Frames(14);
    REQUIRE(home.magic.skills.at(second.actor)[11].base == 65.f);
    REQUIRE(home.magic.shouts.at(second.actor) == training.shouts);
    for (const auto race : {0xcdd84u, 0x13746u})
    {
        // SetAppearance clears the old private base's training before SwitchRace.
        home.actors.reenter = [&] {
            REQUIRE(home.actors.calls.back() == BuildStep::Appearance);
            home.magic.trained.erase(second.actor);
            home.magic.skills.erase(second.actor);
            home.magic.shouts.erase(second.actor);
        };
        owner.looks.race = race;
        guest.game.Actors().Report(owner);
        Frames(15);
        CHECK(copy.key.registration == registration);
        CHECK(copy.looks.race == race);
        CHECK(home.magic.skills.at(second.actor)[11].base == 65.f);
        CHECK(home.magic.shouts.at(second.actor) == training.shouts);
        const auto model = copy.key.model;
        const auto writes = home.magic.skillWrites;
        if (race == 0xcdd84)
            training.shouts.push_back(howl);
        else
            training.shouts.pop_back();
        // No simultaneous appearance or effect change to trigger a new report.
        guest.magic.local[second.actor] = caster;
        Frames(14);
        CHECK(copy.key.model == model);
        CHECK(home.magic.skillWrites == writes);
        CHECK(home.magic.shouts.at(second.actor) == training.shouts);
        if (race == 0xcdd84)
        {
            JoinThird();
            CHECK(other.magic.shouts.at(second.actor) == training.shouts);
        }
    }
    CHECK(other.magic.shouts.at(second.actor) == training.shouts);
    host.Leave(ben);
    guests = {&other};
    Frames(3);
    CHECK_FALSE(home.magic.shouts.contains(second.actor));
}

TEST_CASE_METHOD(FightGames, "A player copy keeps Havok after switching into Beast Form and back",
                 "[copies][copy-looks][req:features/actors:E16]")
{
    auto guestOwner = Dressed(second);
    auto hostOwner = Dressed(first);
    REQUIRE(home.actors.HasHavok(second.actor));
    REQUIRE(guest.actors.HasHavok(first.actor));

    for (const auto race : {0xcdd84u, 0x13746u})
    {
        guestOwner.looks.race = race;
        guest.game.Actors().Report(guestOwner);
        hostOwner.looks.race = race;
        home.game.Actors().Report(hostOwner);
        Frames(15);
        CHECK(home.actors.actors.at(second.actor).looks.race == race);
        CHECK(guest.actors.actors.at(first.actor).looks.race == race);
        CHECK(home.actors.HasHavok(second.actor));
        CHECK(guest.actors.HasHavok(first.actor));
    }
}

TEST_CASE_METHOD(FightGames, "A relayed Firebolt announces its entry once even if the victim resists",
                 "[magic][friendly-fire][req:features/magic:R1][req:general/once:R1]")
{
    const bool resisted = GENERATE(false, true);
    const SpellLanding bolt{second, first, 0x12fd0, 0x12f03, 0, 25.f};
    home.magic.outcome = resisted ? SpellResult::Refused : SpellResult::Attacked;
    guest.magic.input->Post(bolt);
    Frames(10);
    CHECK(home.magic.attempts == std::vector{bolt});
    CHECK(home.magic.applyEvents == std::vector{bolt});
    CHECK(home.magic.applied.size() == (resisted ? 0u : 1u));
    CHECK(guest.magic.applyEvents.empty());
}
