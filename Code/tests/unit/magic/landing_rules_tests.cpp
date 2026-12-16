#include <catch2/catch.hpp>
#include <magic/rules/Auras.h>
#include <magic/rules/Casting.h>
#include <magic/rules/Channels.h>
#include <magic/rules/Effects.h>

using namespace Coop;

namespace
{
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife here{SubjectId{0x14}, LifeId{1}}, mage{SubjectId{0x20}, LifeId{3}};

CopyView View()
{
    CopyView view;
    view.here = view.host = host;
    view.local = here;
    for (const auto& [body, owner] : {std::pair{here, host}, std::pair{mage, guest}})
    {
        auto& row = view.actors[body.actor];
        row.record.owner = owner;
        row.record.player = true;
        row.record.actor.body = body;
        row.binding = ActorKey{.body = body, .registration = 1};
        row.ready = true;
    }
    return view;
}

LandingTarget Ready()
{
    LandingTarget facts;
    facts.present = facts.caster = facts.trained = true;
    facts.from = SpellSide::OtherPlayer;
    return facts;
}
} // namespace

TEST_CASE("A landing waits for its bodies and training but refuses a changed target", "[magic][landing]")
{
    CHECK(CheckLanding(Ready()) == LandingCheck::Ready);
    auto facts = Ready();
    facts.present = false;
    CHECK(CheckLanding(facts) == LandingCheck::Wait);
    facts = Ready();
    facts.trained = false;
    CHECK(CheckLanding(facts) == LandingCheck::Wait);
    facts.together = true;
    CHECK(CheckLanding(facts) == LandingCheck::Refuse);
    facts = Ready();
    facts.dead = true;
    CHECK(CheckLanding(facts) == LandingCheck::Refuse);
    facts.kind = LandingKind::Raise;
    CHECK(CheckLanding(facts) == LandingCheck::Ready);
    facts = Ready();
    facts.from = SpellSide::Npc;
    CHECK(CheckLanding(facts) == LandingCheck::Refuse);
    facts = Ready();
    facts.kind = LandingKind::HitSpell;
    facts.mode = ActorMode::Copy;
    CHECK(CheckLanding(facts) == LandingCheck::Refuse);
}

TEST_CASE("A spell reads the caster's training only for an eligible remote landing", "[magic][landing]")
{
    auto facts = Ready();
    CHECK(facts.ReadTraining());
    facts.together = true;
    CHECK_FALSE(facts.ReadTraining());
    facts = Ready();
    facts.casterDead = true;
    CHECK_FALSE(facts.RemoteCaster());
    facts = Ready();
    facts.byObject = true;
    CHECK_FALSE(facts.ReadTraining());
    facts = Ready();
    facts.protect = true;
    CHECK_FALSE(facts.ReadSource());
    facts = Ready();
    facts.dead = true;
    CHECK_FALSE(facts.MatchesLife());
    facts.kind = LandingKind::Raise;
    CHECK(facts.ReadSource());
}

TEST_CASE("A placed caster's effect reaches only this game's player", "[magic][landing]")
{
    LandingTarget facts;
    facts.present = facts.byObject = facts.object = facts.here = true;
    CHECK(CheckLanding(facts) == LandingCheck::Ready);
    facts.here = false;
    CHECK(CheckLanding(facts) == LandingCheck::Refuse);
    facts.here = true;
    facts.object = false;
    CHECK(CheckLanding(facts) == LandingCheck::Refuse);
}

TEST_CASE("Only a connected guest waits for the host to create a summon", "[magic][landing]")
{
    CHECK_FALSE(BlocksSummon(std::nullopt));
    CHECK_FALSE(BlocksSummon(false));
    CHECK(BlocksSummon(true));
}

TEST_CASE("A shared success runs here and the perk spell belongs to its attacker", "[magic][landing]")
{
    CHECK(LandsHere(SpellLandingStep::ShareSuccess));
    CHECK_FALSE(LandsHere(SpellLandingStep::AskOwner));
    CHECK(LandingAuthor(SpellSide::Player, true, true) == SpellSide::OtherPlayer);
    CHECK(LandingAuthor(SpellSide::Player, true, false) == SpellSide::Player);
    CHECK(LandedResult(true, false, 1) == SpellResult::Attacked);
    CHECK(LandedResult(true, true, 1) == SpellResult::Applied);
    CHECK(LandedResult(false, false, 1) == SpellResult::Applied);
}

TEST_CASE("A held effect answers by spell, effect or keyword for that life only", "[magic][effects]")
{
    AuraState state;
    state.body = mage;
    state.held = {{0x100, 0x200}, {0x101, 0x201}};
    CHECK(FindHeldEffect(&state, mage, {{}, 0x201}).found);
    const std::vector<uint32_t> keyed{0x201};
    const auto answer = FindHeldEffect(&state, mage, {{}, 0, keyed});
    CHECK(answer.found);
    CHECK(answer.spell == 0x101);
    CHECK_FALSE(FindHeldEffect(&state, mage, {{}, 0x300}).found);
    CHECK_FALSE(FindHeldEffect(&state, {mage.actor, LifeId{4}}, {{}, 0x201}).found);
    CHECK_FALSE(FindHeldEffect(nullptr, mage, {{}, 0x201}).found);
}

TEST_CASE("The caster's own sight stays private", "[magic][effects]")
{
    CHECK(PersonalEffect({.sightKeyword = true}));
    CHECK_FALSE(PersonalEffect({}));
    CHECK(PublishesFlash(true, true, false, CombatSide::Npc));
    CHECK(PublishesFlash(true, true, false, CombatSide::Here));
    CHECK_FALSE(PublishesFlash(true, true, true, CombatSide::Here));
    CHECK_FALSE(PublishesFlash(true, true, false, CombatSide::OtherPlayer));
    CHECK_FALSE(PublishesFlash(true, true, false, CombatSide::World));
    CHECK_FALSE(PublishesFlash(true, true, false, CombatSide::NpcCopy));
    CHECK_FALSE(PublishesFlash(true, true, false, CombatSide::UnboundCopy));
    const std::vector<std::optional<PrivacyFacts>> open{PrivacyFacts{}}, hidden{PrivacyFacts{}, PrivacyFacts{true}},
        missing{std::nullopt};
    const CastFacts ward{.ward = true};
    CHECK(ShowSpell({}, open) == CastingStep::None);
    CHECK(ShowSpell(ward, open) == CastingStep::Once);
    CHECK(ShowSpell(ward, hidden) == CastingStep::None);
    CHECK(ShowSpell(ward, missing) == CastingStep::None);
}

TEST_CASE("Restoration practice needs a shared heal from another player", "[magic][healing]")
{
    HealFacts heal{.applied = 1,
                   .scale = .5f,
                   .seconds = .1f,
                   .health = true,
                   .here = true,
                   .shared = true,
                   .caster = SpellSide::OtherPlayer};
    CHECK(HealShare(heal) == .5f);
    heal.concentration = true;
    CHECK(HealShare(heal) == Approx(.05f));
    heal.caster = SpellSide::Player;
    CHECK_FALSE(HealShare(heal));

    PracticeFacts practice{
        .alive = true, .healing = true, .byEffect = true, .restoration = true, .amount = 10, .share = .5f};
    CHECK(PracticeAward(practice) == 5.f);
    practice.share = 0;
    CHECK_FALSE(PracticeAward(practice));
    practice.share = .5f;
    practice.hostile = true;
    CHECK_FALSE(PracticeAward(practice));
}

TEST_CASE("A new cast replaces the hand's channel and a repeat is ignored", "[magic][casting]")
{
    const HandCast flames{mage, 0x100, 0, false, true};
    const HandCast bolt{mage, 0x101};
    CHECK(RouteCast(nullptr, flames) == CastRoute::Hold);
    CHECK(RouteCast(&flames, flames) == CastRoute::Ignore);
    CHECK(RouteCast(&flames, bolt) == CastRoute::ReplaceOnce);
    CHECK(RouteCast(nullptr, bolt) == CastRoute::Once);
    CHECK(RouteCast(&flames, {mage}) == CastRoute::Stop);
    CHECK(RouteCast(nullptr, {mage}) == CastRoute::Ignore);

    const auto view = View();
    CHECK(ReceiveCast(view, flames, nullptr) == CastRoute::Hold);
    CHECK(ReceiveCast(view, {here, 0x101}, nullptr) == CastRoute::Ignore);
    CHECK(ReceiveCast(view, {{mage.actor, LifeId{9}}, 0x101}, nullptr) == CastRoute::Ignore);
}

TEST_CASE("A refused channel waits for a new registration", "[magic][casting]")
{
    const auto view = View();
    const auto& row = view.actors.at(mage.actor);
    CHECK(ChannelDue(&row, {}, UINT64_MAX, 0));
    CHECK_FALSE(ChannelDue(&row, row.binding, NextChannelCheck(SpellResult::Refused, 100), 1u << 30));
    CHECK_FALSE(ChannelDue(&row, row.binding, NextChannelCheck(SpellResult::Applied, 100), 349));
    CHECK(ChannelDue(&row, row.binding, NextChannelCheck(SpellResult::Applied, 100), 350));
    CHECK_FALSE(ChannelDue(nullptr, {}, 0, 100));
}

TEST_CASE("A healing credit matches its exact effect before it expires", "[magic][healing]")
{
    SpellLanding effect;
    effect.caster = mage;
    effect.target = here;
    effect.spell = 0x100;
    effect.effect = 0x200;
    const ActorFacts player{here, host, true, true};
    const auto credit = OpenHealCredit(effect, player, 1000);
    REQUIRE(credit);
    const std::deque credits{*credit};
    HealUse use{mage, here, 0x100, 0x200};
    CHECK(MatchHealCredit(credits, use, 5999) == size_t{0});
    CHECK_FALSE(MatchHealCredit(credits, use, 6000));
    use.entry = 1;
    CHECK_FALSE(MatchHealCredit(credits, use, 2000));
    CHECK(DropsOldest(credits, 6000));
    CHECK_FALSE(DropsOldest(credits, 5999));
    CHECK(LosesCredit(*credit, mage));
    effect.object = 5;
    CHECK_FALSE(OpenHealCredit(effect, player, 1000));
}

TEST_CASE("The aura scan reads at most twelve bodies and pauses after the last", "[magic][auras]")
{
    CopyView view;
    view.here = host;
    for (uint32_t i = 1; i <= 15; ++i)
    {
        auto& row = view.actors[SubjectId{i}];
        row.record.owner = host;
    }
    const auto first = ScanAuras(view, {}, 0, 1000);
    CHECK(first.bodies.size() == 12);
    CHECK(first.cursor == SubjectId{12});
    CHECK(first.next == 0);
    const auto rest = ScanAuras(view, first.cursor, first.next, 1000);
    CHECK(rest.bodies.size() == 3);
    CHECK(rest.cursor == SubjectId{});
    CHECK(rest.next == 1300);
    CHECK(ScanAuras(view, {}, rest.next, 1299).bodies.empty());
}

TEST_CASE("Training gathers over several notices and a new body takes all of it", "[magic][auras]")
{
    AuraState before;
    before.body = mage;
    before.training.emplace();
    auto after = before;
    after.training->perks[5] = 1;
    const auto perks = MergeTraining({}, &before, after);
    CHECK((perks.perks && !perks.skills));
    auto last = after;
    last.training->shouts = {7};
    const auto both = MergeTraining(perks, &after, last);
    CHECK((both.perks && both.shouts && !both.spells));
    CHECK(MergeTraining({}, nullptr, after).spells);

    const auto view = View();
    const auto& row = view.actors.at(mage.actor);
    ShownAura shown{.binding = *row.binding, .needed = {}, .check = 900};
    CHECK_FALSE(RefreshAura(shown, last, &row, 899));
    CHECK_FALSE(RefreshAura(shown, last, &row, 900)->needed.Any());
    shown.binding.registration = 99;
    CHECK(RefreshAura(shown, last, &row, 0)->needed.spells);
    CHECK(TrainingDue(shown, last, false).skills);
}

TEST_CASE("A spell waits for its caster's training and retries only a missing body", "[magic][landing]")
{
    const auto view = View();
    SpellLanding effect;
    effect.caster = mage;
    effect.target = here;
    AuraState trained;
    trained.body = mage;
    trained.training.emplace();
    const auto wait = PlanMagic(view, effect, 0, &trained, nullptr, 100);
    CHECK(wait.step == MagicStep::Wait);
    const ShownAura shown{.binding = {.body = mage}, .needed = {}};
    CHECK(PlanMagic(view, effect, wait.until, &trained, &shown, 1099).step == MagicStep::Run);
    CHECK(PlanMagic(view, effect, wait.until, &trained, &shown, 1100).step == MagicStep::Expire);
    effect.target.life = LifeId{9};
    CHECK(PlanMagic(view, effect, 0, nullptr, nullptr, 100).step == MagicStep::Drop);
    CHECK(RetriesMagic(SpellResult::Missing));
    CHECK_FALSE(RetriesMagic(SpellResult::Refused));
    CHECK_FALSE(ProvokesFight(SpellResult::Attacked, &view.actors.at(here.actor)));
}
