#include <catch2/catch.hpp>
#include <limits>
#include <magic/rules/Casting.h>
using namespace Coop;
TEST_CASE("The player's spell is judged at the caster, an NPC or object at the struck player", "[EffectRules]")
{
    using enum SpellSide;
    CHECK(JudgeLanding({Player, OtherPlayer}) == SpellLandingStep::AskOwner);
    CHECK(JudgeLanding({Player, NpcCopy}) == SpellLandingStep::AskOwner);
    CHECK(JudgeLanding({Player, Npc}) == SpellLandingStep::Native);
    CHECK(JudgeLanding({Npc, Player}) == SpellLandingStep::Native);
    CHECK(JudgeLanding({World, Npc}) == SpellLandingStep::Native);
    CHECK(JudgeLanding({World, NpcCopy}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({OtherPlayer, NpcCopy}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({NpcCopy, Player}) == SpellLandingStep::Native);
    CHECK(JudgeLanding({World, Player}) == SpellLandingStep::Native);
    CHECK(JudgeLanding({Npc, OtherPlayer}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({World, OtherPlayer}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({OtherPlayer, Player}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({OtherPlayer, Npc}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({Hidden, Player}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({Player, OtherPlayer, false, false, false, true}) == SpellLandingStep::Ignore);
}
TEST_CASE("Mind control between players is refused on the caster and recipient sides", "[EffectRules][req:party/between-players:R1]")
{
    using enum SpellSide;
    for (const auto control : {ControlEffect::Mind, ControlEffect::Command})
    {
        CHECK_FALSE(CanInfluence(Player, OtherPlayer, control));
        CHECK_FALSE(CanInfluence(OtherPlayer, Player, control));
        CHECK_FALSE(CanInfluence(OtherPlayer, OtherPlayer, control));
        CHECK(CanInfluence(Player, NpcCopy, control));
        CHECK(CanInfluence(OtherPlayer, Npc, control));
    }
    CHECK(CanInfluence(Player, OtherPlayer, ControlEffect::None));
    CHECK(CanInfluence(Npc, Player, ControlEffect::Mind));
    CHECK(CanInfluence(Player, Player, ControlEffect::Mind));
    CHECK_FALSE(CanInfluence(Npc, Player, ControlEffect::Command));
    CHECK_FALSE(CanInfluence(World, Player, ControlEffect::Command));
}

TEST_CASE("A player never acquires a commander or a reanimated life", "[EffectRules][req:party/between-players:R1]")
{
    const PlayerId guest{33}, host{12};
    const ActorFacts from{{SubjectId{44}, LifeId{72}}, guest, true, true};
    ActorFacts dead{{SubjectId{48}, LifeId{82}}, host, true, false};
    SpellLanding raise{from.body, dead.body, 123, 456};
    raise.kind = LandingKind::Raise;
    CHECK_FALSE(AcceptLanding(guest, host, raise, from, dead, {}, {}));
    const ActorFacts standing{dead.body, host, true, true};
    CHECK_FALSE(AcceptEffects(host, AuraState{dead.body, from.body}, standing, from));
    CHECK_FALSE(AcceptEffects(host, AuraState{dead.body, {}, true}, standing, from));
    dead.player = false;
    CHECK(AcceptLanding(guest, host, raise, from, dead, {}, {}));
}
TEST_CASE("Summoning is shared only after a guest's own successful add", "[EffectRules]")
{
    using enum SpellSide;
    const auto kind = LandingKind::Summon;
    CHECK(JudgeLanding({Player, Player, true, true, false, false, kind}) == SpellLandingStep::ShareSuccess);
    CHECK(JudgeLanding({Player, Player, true, false, false, false, kind}) == SpellLandingStep::Native);
    CHECK(JudgeLanding({OtherPlayer, OtherPlayer, true, false, false, false, kind}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({Player, Player, true, true}) == SpellLandingStep::Native);
    CHECK(JudgeLanding({Player, Player, true, true, true}) == SpellLandingStep::Native);
    CHECK(JudgeLanding({Player, OtherPlayer, false, false, true}) == SpellLandingStep::Ignore);
    CHECK(ShowCast({.concentration = true, .personal = true}) == CastingStep::None);
}
TEST_CASE("An actor's concentration runs on copies while each trap jet travels by launch", "[EffectRules]")
{
    using enum SpellSide;
    CHECK(ShowCast({.concentration = true}) == CastingStep::Hold);
    CHECK(ShowCast({.ward = true}) == CastingStep::Once);
    CHECK(ShowCast({.invisible = true}) == CastingStep::Once);
    CHECK(ShowCast({}) == CastingStep::None);
    CHECK(JudgeShot(NpcCopy, true, true, false) == ShotStep::Native);
    CHECK(JudgeShot(OtherPlayer, false, false, false) == ShotStep::Suppress);
    CHECK(JudgeShot(Player, false, true, false) == ShotStep::Send);
    CHECK(JudgeShot(World, true, false, false) == ShotStep::Send);
    CHECK(JudgeShot(World, false, true, false) == ShotStep::Native);
    CHECK(JudgeShot(Player, true, true, true) == ShotStep::Send);
    CHECK(JudgeShot(OtherPlayer, true, false, true) == ShotStep::Suppress);
}
TEST_CASE("Instant persistent art can flash once, a concentration pulse cannot", "[EffectRules]")
{
    CHECK(FlashVisual(true, false, true, 0, true));
    CHECK(FlashVisual(true, false, false, 500, true));
    CHECK_FALSE(FlashVisual(true, false, true, 0, false));
    CHECK_FALSE(FlashVisual(true, false, true, 1, true));
    CHECK_FALSE(FlashVisual(true, true, true, 0, true));
    CHECK_FALSE(FlashVisual(true, true, false, 0, true));
    CHECK_FALSE(FlashVisual(false, false, false, 0, true));
}
TEST_CASE("Spell target skips dispelled and usage-monitor rows and keeps searching", "[EffectRules]")
{
    AuraState state;
    state.held = {{44, 101, true}, {44, 0x14b}, {0, 101}, {45, 101}};
    CHECK_FALSE(IsSpellTarget(state, 0));
    CHECK_FALSE(IsSpellTarget(state, 44));
    CHECK(IsSpellTarget(state, 45));
    state.held.push_back({44, 102});
    CHECK(IsSpellTarget(state, 44));
}

TEST_CASE("A copy can know a held effect even when its source spell has no shared form number",
          "[OwnerEffects][req:features/magic:R1]")
{
    const ActorFacts actor{{SubjectId{44}, LifeId{72}}, PlayerId{33}, true, true};
    AuraState state{actor.body, {}, false, {{0, 0x9f28f}}};
    CHECK_FALSE(EmptyEffects(state));
    CHECK(AcceptEffects(actor.owner, state, actor, {}));
    state.held.front().spell = 0xff000112;
    CHECK_FALSE(AcceptEffects(actor.owner, state, actor, {}));
    state.held.front() = {0xa0370, 0};
    CHECK_FALSE(AcceptEffects(actor.owner, state, actor, {}));
}

TEST_CASE("Perks belong to a single live player registration, and empty clears the copy", "[EffectRules]")
{
    const PlayerId guest{33}, host{12};
    ActorFacts body{{SubjectId{44}, LifeId{72}}, guest, true, true};
    AuraState state{body.body};
    auto& training = state.training.emplace();
    training.perks = {{0xfe001abc, 2}};
    CHECK_FALSE(EmptyEffects(state));
    CHECK(AcceptEffects(guest, state, body, {}));
    CHECK_FALSE(AcceptEffects(host, state, body, {}));
    body.player = false;
    CHECK_FALSE(AcceptEffects(guest, state, body, {}));
    body.player = true;
    training.perks = {{0xff000000, 1}, {1, 0}, {2, 1}};
    CHECK(AcceptEffects(guest, state, body, {}));
    CHECK(DiscardInvalidPerks(training) == 2);
    CHECK(training.perks == PerkRanks{{2, 1}});
    training.perks.clear();
    training.shouts = {0xcf790, 0x13e07};
    CHECK(AcceptEffects(guest, state, body, {}));
    training.shouts.back() = 0xff000021;
    CHECK_FALSE(AcceptEffects(guest, state, body, {}));
    training.shouts.back() = 0xcf790;
    CHECK_FALSE(AcceptEffects(guest, state, body, {}));
    training.shouts.clear();
    training.skills.back().damage = std::numeric_limits<float>::infinity();
    CHECK_FALSE(AcceptEffects(guest, state, body, {}));
    state.training.reset();
    CHECK(AcceptEffects(guest, state, body, {}));
    CHECK(EmptyEffects(state));
}

TEST_CASE("A crafted landing identifies exactly one ordered entry without local form numbers", "[EffectRules]")
{
    const PlayerId guest{33}, host{12};
    const ActorFacts from{{SubjectId{44}, LifeId{72}}, guest, true, true};
    const ActorFacts to{{SubjectId{48}, LifeId{82}}, host, false, true};
    SpellLanding hit{from.body, to.body, 0, 456};
    const auto valid = [&] { return AcceptLanding(guest, host, hit, from, to, {}, {}); };
    CHECK_FALSE(valid());
    auto& recipe = hit.crafted.emplace();
    recipe.effects.push_back({ItemId{456}, 10.f, 0, 12, 8.f});
    for (const auto kind : {RecipeKind::Weapon, RecipeKind::Armor, RecipeKind::Potion, RecipeKind::Poison})
    {
        recipe.kind = kind;
        CHECK(valid());
    }
    SECTION("A plugin form and a recipe are mutually exclusive")
    {
        hit.spell = 123;
    }
    SECTION("No unrecognized manager")
    {
        recipe.kind = static_cast<RecipeKind>(16);
    }
    SECTION("A local id cannot stand in for a spell")
    {
        hit.spell = 0xff001234;
    }
    SECTION("The source cannot be two different things")
    {
        hit.source = 777;
        hit.sourceIsSpell = true;
    }
    SECTION("The selected index must exist")
    {
        hit.entry = 1;
    }
    SECTION("The selected entry must agree")
    {
        hit.effect = 123;
    }
    SECTION("Even unselected slots must name stable effects")
    {
        recipe.effects.push_back({ItemId{0xff000007}});
    }
    SECTION("No invalid magnitudes")
    {
        recipe.effects[0].magnitude = std::numeric_limits<float>::quiet_NaN();
    }
    SECTION("No invalid costs")
    {
        recipe.effects[0].cost = std::numeric_limits<float>::infinity();
    }
    SECTION("No oversized recipes")
    {
        recipe.effects.resize(257, recipe.effects.front());
    }
    CHECK_FALSE(valid());
}

TEST_CASE("An attack perk selects a whole spell on the attacker and Skyrim casts it once on the victim",
          "[EffectRules]")
{
    const PlayerId guest{33}, host{12};
    const ActorFacts from{{SubjectId{44}, LifeId{72}}, guest, true, true};
    const ActorFacts to{{SubjectId{48}, LifeId{82}}, host, false, true};
    SpellLanding proc{.caster = from.body, .target = to.body, .spell = 123, .kind = LandingKind::HitSpell};
    AuraState state{from.body};
    CHECK_FALSE(AcceptLanding(guest, host, proc, from, to, {}, {}, &state));
    state.training.emplace().perks = {{88, 1}};
    CHECK(AcceptLanding(guest, host, proc, from, to, {}, {}, &state));
    CHECK_FALSE(AcceptLanding(host, host, proc, from, to, {}, {}, &state));
    CHECK_FALSE(AcceptLanding(guest, host, proc, from, to, ActionId{8}, ActionId{8}, &state));
    state.body.life = LifeId{33};
    CHECK_FALSE(AcceptLanding(guest, host, proc, from, to, {}, {}, &state));
    state.body = from.body;
    proc.effect = 456;
    CHECK_FALSE(AcceptLanding(guest, host, proc, from, to, {}, {}, &state));
    CHECK(JudgeLanding({SpellSide::NpcCopy, SpellSide::NpcCopy, true, true}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({SpellSide::Npc, SpellSide::Npc, true, false}) == SpellLandingStep::Native);
}

TEST_CASE("Protection and fellow riders refuse even a correctly identified player spell", "[EffectRules]")
{
    const PlayerId guest{33}, host{12};
    const ActorFacts from{{SubjectId{44}, LifeId{72}}, guest, true, true};
    ActorFacts to{{SubjectId{48}, LifeId{82}}, host, true, true};
    const SpellLanding hit{from.body, to.body, 123, 456};
    const ActionId ride{22};
    CHECK(AcceptLanding(guest, host, hit, from, to, {}, {}));
    CHECK_FALSE(AcceptLanding(guest, host, hit, from, to, ride, ride));
    to.use = Claim{Role::Victim, ride};
    CHECK_FALSE(AcceptLanding(guest, host, hit, from, to, {}, {}));
}

TEST_CASE("Invisibility alone is a lasting effect until its total strength reaches zero",
          "[stealth][EffectRules][req:party/between-players:R1]")
{
    const ActorFacts player{{SubjectId{1}, LifeId{1}}, PlayerId{2}, true, true};
    AuraState aura{player.body};
    CHECK(EmptyEffects(aura));
    aura.invisibility = 30.f;
    CHECK_FALSE(EmptyEffects(aura));
    CHECK(AcceptEffects(player.owner, aura, player, {}));
    aura.invisibility = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(AcceptEffects(player.owner, aura, player, {}));
}

TEST_CASE("The host checks the healed player's life, origin, order and observed share",
          "[EffectRules][healing][req:party/between-players:R3]")
{
    const ActorFacts source{{SubjectId{12}, LifeId{2}}, PlayerId{5}, true, true};
    const ActorFacts target{{SubjectId{13}, LifeId{8}}, PlayerId{7}, true, true};
    HealUse use{source.body, target.body, 12, 13, 2, .4f, 3};
    CHECK(AcceptHeal(target.owner, use, source, target, 2));
    CHECK_FALSE(AcceptHeal(source.owner, use, source, target, 2));
    CHECK_FALSE(AcceptHeal(target.owner, use, source, target, 3));
    auto npc = target;
    npc.player = false;
    CHECK_FALSE(AcceptHeal(target.owner, use, source, npc, 2));
    auto stale = target;
    stale.body.life = LifeId{9};
    CHECK_FALSE(AcceptHeal(target.owner, use, source, stale, 2));
    for (const float value : {0.f, -1.f, 1.1f, std::numeric_limits<float>::quiet_NaN()})
    {
        use.scale = value;
        CHECK_FALSE(AcceptHeal(target.owner, use, source, target, 2));
    }
}

TEST_CASE("Only a host's direct object cast may ask the living player to run its add",
          "[EffectRules][req:features/magic:E1]")
{
    using enum SpellSide;
    LandingFacts direct{.from = World, .to = OtherPlayer, .direct = true};
    CHECK(JudgeLanding(direct) == SpellLandingStep::AskOwner);
    direct.guest = true;
    CHECK(JudgeLanding(direct) == SpellLandingStep::Ignore);
    direct.guest = false;
    direct.direct = false;
    CHECK(JudgeLanding(direct) == SpellLandingStep::Ignore);

    const PlayerId host{1}, guest{2};
    ActorFacts target{{SubjectId{6}, LifeId{2}}, guest, true, true};
    SpellLanding effect{{}, target.body, 123, 456};
    effect.object = 12;
    CHECK(AcceptLanding(host, host, effect, {}, target, {}, {}));
    CHECK_FALSE(AcceptLanding(guest, host, effect, {}, target, {}, {}));
    target.alive = false;
    CHECK_FALSE(AcceptLanding(host, host, effect, {}, target, {}, {}));
    target.alive = true;
    effect.caster = target.body;
    CHECK_FALSE(AcceptLanding(host, host, effect, {}, target, {}, {}));
    effect.caster = {};
    effect.object = 0xff000123;
    CHECK_FALSE(AcceptLanding(host, host, effect, {}, target, {}, {}));
}

TEST_CASE("A game applies another player's landing, a placed object's on its own player, and the host's scripts on a guest",
          "[EffectRules][req:features/magic:R1][req:features/magic:E1]")
{
    using enum SpellSide;
    CHECK(MayLand({.from = OtherPlayer, .to = Player}, false));
    CHECK(MayLand({.from = OtherPlayer, .to = Npc, .kind = LandingKind::Raise}, true));
    CHECK_FALSE(MayLand({.from = OtherPlayer, .to = Npc, .together = true}, false));

    CHECK(MayLand({.from = World, .to = Player}, false));
    CHECK_FALSE(MayLand({.from = World, .to = Npc}, false));
    CHECK_FALSE(MayLand({.from = World, .to = Player, .kind = LandingKind::HitSpell}, false));

    // A guest's player cast on itself by a script, or by the host's NPC.
    const LandingFacts itself{.from = Player, .to = Player, .same = true, .guest = true};
    const LandingFacts npc{.from = NpcCopy, .to = Player, .guest = true};
    for (const auto& script : {itself, npc})
    {
        CHECK(MayLand(script, false));
        CHECK_FALSE(MayLand(script, true)); // a crafted item's effect is never a script's
        auto other = script;
        other.guest = false;
        CHECK_FALSE(MayLand(other, false));
        other = script;
        other.kind = LandingKind::HitSpell;
        CHECK_FALSE(MayLand(other, false));
        other = script;
        other.together = true;
        CHECK_FALSE(MayLand(other, false));
    }
    CHECK_FALSE(MayLand({.from = NpcCopy, .to = OtherPlayer, .guest = true}, false));
    CHECK_FALSE(MayLand({.from = Npc, .to = Player}, false));
}

TEST_CASE("Host script direct casts from a guest copy on itself or a host NPC reach the guest once",
          "[EffectRules][req:features/magic:E1]")
{
    using enum SpellSide;
    // Direct 55744 script casts on host targeting a guest copy: World, Player, Npc, and self-casting OtherPlayer.
    CHECK(JudgeLanding({.from = World, .to = OtherPlayer, .direct = true}) == SpellLandingStep::AskOwner);
    CHECK(JudgeLanding({.from = Player, .to = OtherPlayer, .direct = true}) == SpellLandingStep::AskOwner);
    CHECK(JudgeLanding({.from = Npc, .to = OtherPlayer, .direct = true}) == SpellLandingStep::AskOwner);
    CHECK(JudgeLanding({.from = OtherPlayer, .to = OtherPlayer, .same = true, .direct = true}) ==
          SpellLandingStep::AskOwner);
    // Other casters or non-direct ordinary spells the copy shows must still be ignored so nothing lands twice.
    CHECK(JudgeLanding({.from = OtherPlayer, .to = OtherPlayer, .same = true, .direct = false}) ==
          SpellLandingStep::Ignore);
    CHECK(JudgeLanding({.from = OtherPlayer, .to = OtherPlayer, .same = false, .direct = true}) ==
          SpellLandingStep::Ignore);
    CHECK(JudgeLanding({.from = Npc, .to = OtherPlayer, .direct = false}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({.from = World, .to = OtherPlayer, .direct = false}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({.from = NpcCopy, .to = OtherPlayer, .direct = true}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({.from = Hidden, .to = OtherPlayer, .direct = true}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({.from = OtherPlayer, .to = OtherPlayer, .same = true, .guest = true, .direct = true}) ==
          SpellLandingStep::Ignore);
    CHECK(JudgeLanding({.from = Npc, .to = OtherPlayer, .guest = true, .direct = true}) == SpellLandingStep::Ignore);
    CHECK(JudgeLanding({.from = OtherPlayer, .to = OtherPlayer, .same = true, .privateEffect = true, .direct = true}) ==
          SpellLandingStep::Ignore);
    CHECK(JudgeLanding({.from = OtherPlayer, .to = OtherPlayer, .same = true, .kind = LandingKind::Summon,
                        .direct = true}) == SpellLandingStep::Ignore);

    const PlayerId host{1}, guest{2};
    ActorFacts target{{SubjectId{6}, LifeId{2}}, guest, true, true};
    ActorFacts npc{{SubjectId{9}, LifeId{1}}, host, false, true};
    const ActionId ride{7};

    // Host script self-cast (e.g. Gift of Charity: Spell.Cast(player, player)), even while mounted.
    SpellLanding selfCast{target.body, target.body, 0xeef58, 0xd6947};
    CHECK(AcceptLanding(host, host, selfCast, target, target, ride, ride));
    CHECK_FALSE(AcceptLanding(guest, host, selfCast, target, target, {}, {}));
    target.alive = false;
    CHECK_FALSE(AcceptLanding(host, host, selfCast, target, target, {}, {}));
    target.alive = true;
    target.use = Claim{Role::Victim, ride};
    CHECK_FALSE(AcceptLanding(host, host, selfCast, target, target, {}, {}));
    target.use.reset();
    selfCast.crafted.emplace().effects.push_back({ItemId{0xd6947}});
    selfCast.spell = 0;
    CHECK_FALSE(AcceptLanding(host, host, selfCast, target, target, {}, {}));

    // Host script NPC cast onto a guest copy (e.g. Spell.Cast(akSpeaker, player)).
    const SpellLanding npcCast{npc.body, target.body, 0xeef58, 0xd6947};
    CHECK(AcceptLanding(host, host, npcCast, npc, target, {}, {}));
    CHECK_FALSE(AcceptLanding(guest, host, npcCast, npc, target, {}, {}));
    npc.alive = false;
    CHECK_FALSE(AcceptLanding(host, host, npcCast, npc, target, {}, {}));
}

TEST_CASE("Unblamed guest script launches cannot supply a shooter, weapon or ordinary trap",
          "[EffectRules][req:features/magic:E3]")
{
    const PlayerId host{1}, guest{2};
    SpellFlight shot{.projectile = 21, .cell = 22, .spell = 23, .scripted = true};
    CHECK(AcceptSpellFlight(guest, host, shot, {}));
    CHECK_FALSE(AcceptSpellFlight(host, host, shot, {}));
    CHECK(CanReplayShot(shot, false, false));
    CHECK_FALSE(CanReplayShot(shot, false, true));
    CHECK_FALSE(CanReplayShot(shot, true, false));
    CHECK(JudgeShot(SpellSide::World, false, false, false, true) == ShotStep::Send);
    shot.weapon = 41;
    CHECK_FALSE(AcceptSpellFlight(guest, host, shot, {}));
    shot.weapon = 0;
    shot.object = 42;
    CHECK_FALSE(AcceptSpellFlight(guest, host, shot, {}));
    shot.object = 0;
    shot.scripted = false;
    CHECK_FALSE(AcceptSpellFlight(guest, host, shot, {}));
}

TEST_CASE("A copy knows its player's added spells and those on its base, once each", "[EffectRules][copies]")
{
    const std::vector<uint32_t> added{0x2B96C}, base{0x12FCD, 0x12FCC, 0x2B96C};
    CHECK(KnownSpells(added, base) == std::vector<uint32_t>{0x2B96C, 0x12FCD, 0x12FCC});
    CHECK(KnownSpells({}, base) == std::vector<uint32_t>{0x12FCD, 0x12FCC, 0x2B96C});
    CHECK(KnownSpells(added, {}) == added);
}
