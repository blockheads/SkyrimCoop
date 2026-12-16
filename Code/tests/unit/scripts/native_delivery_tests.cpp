#include <catch2/catch.hpp>
#include <scripts/DirectTypes.h>
#include <scripts/NativeTypes.h>
#include <scripts/rules/Dispatch.h>

using namespace Coop;

namespace
{
constexpr WorldId world{9};
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife local{SubjectId{100}, LifeId{1}}, second{SubjectId{200}, LifeId{2}};
constexpr ActorKey copy{world, second, 0xff000033};
ScriptView Party()
{
    return {world, host, host, {{host, local}, {guest, second, copy}}};
}
} // namespace

TEST_CASE("Only a player alias on an unstaged nonjournal quest establishes a new personal quest", "[scripts]")
{
    ScriptDefinition quest;
    quest.aliases = 1;
    CHECK(quest.InspectAlias());
    CHECK(BodyRecord(quest.Record("NewNeed", 0x14)));
    CHECK_FALSE(BodyRecord(quest.Record("NewNeed", 0x15)));
    quest.aliases = 2;
    CHECK_FALSE(quest.InspectAlias());
    quest.aliases = 1;
    quest.startEvent = 0;
    CHECK_FALSE(quest.InspectAlias());
    CHECK_FALSE(BodyRecord(quest.Record("NewNeed", 0x14)));
    quest.startEvent = UINT32_MAX;
    quest.staged = true;
    CHECK_FALSE(quest.InspectAlias());
    CHECK(BodyRecord(quest.Record("DLC1PlayerVampireQuest", 0)));
    quest.scenes = true;
    CHECK_FALSE(BodyRecord(quest.Record("DLC1PlayerVampireQuest", 0)));
    CHECK(ScriptDefinition::OriginalRace("::curerace_var"));
    CHECK_FALSE(ScriptDefinition::OriginalRace("::QuestRace_var"));
}

TEST_CASE("A stage must have a live reference and respect Skyrim repeat rules", "[scripts]")
{
    const std::set<uint32_t> learned{3};
    const ScriptRecords records{learned};
    const StageRequest request{3, 4, 10};
    CHECK(records.HostStage(Party(), request) == StageProbe::Reference);
    CHECK(records.HostStage(Party(), request, false) == StageProbe::Ignore);
    CHECK(records.HostStage(Party(), request, true) == StageProbe::Stage);
    CHECK_FALSE(StageFacts{10, false, false, true}.Accept(10));
    CHECK_FALSE(StageFacts{9, false, true, false}.Accept(10));
    CHECK(StageFacts{9, false, true, true}.Accept(10));
    CHECK(StageFacts{10, true, true, false}.Accept(10));
    CHECK(ScriptReplay::KnownReward(Award::TeachWord, true, true));
    CHECK_FALSE(ScriptReplay::KnownReward(Award::TeachWord, false, true));
}

TEST_CASE("Package counters and direct conditions never borrow a missing personal player", "[scripts]")
{
    auto view = Party();
    const ConditionInput package{74, false, false, false, true};
    REQUIRE(package.Inspect(SpatialTest::None));
    CHECK(package.Direct(view, SpatialTest::None, {}, {}).package);
    const auto counters = std::make_shared<std::map<uint32_t, float>>();
    (*counters)[30] = 5.f;
    view.party.back().counters = counters;
    CounterGlobal global{30};
    CHECK(global.Read(view, ScriptCause{world}, copy) == 5.f);
    global.calendar = true;
    CHECK_FALSE(global.Read(view, ScriptCause{world}, copy));
    CHECK_FALSE(CounterGlobal::Personal(5.f, true));

    ScriptCause cause{world, {{}, {}, guest, second}};
    cause.personal = true;
    const ConditionInput direct{27, false, false, true, false, &cause};
    CHECK(direct.Probe(view) == ConditionProbe::Evaluate);
    const auto plan = direct.Direct(view, SpatialTest::None, {}, {});
    REQUIRE(plan.route == ConditionRoute::Character);
    CHECK_FALSE(plan.Bound(host, true, true, {}));
    CHECK(plan.Bound(host, true, true, copy));
    view.party.back().body.life = LifeId{3};
    CHECK(direct.Direct(view, SpatialTest::Sight, {}, {}).route == ConditionRoute::Fail);
    CHECK(direct.Direct(view, SpatialTest::None, {}, {}).route == ConditionRoute::Fail);
    view.local = guest;
    CHECK(direct.Probe(view) == ConditionProbe::Original);
}

TEST_CASE("Speech checks use directed gold and confidence after perk adjustments", "[scripts]")
{
    auto view = Party();
    const auto balances = std::make_shared<ScriptBalances>();
    balances->gold = 100;
    balances->bags[guest][kGold] = 23;
    view.balances = balances;
    ScriptCause cause{world, {{}, {}, guest, second}};
    cause.personal = true;
    CHECK(DirectTest{653}.Bribe(view, cause, 24) == 24.f);
    CHECK(DirectTest{654}.Bribe(view, cause, 24) == 0.f);
    CHECK(DirectTest{654}.Bribe(view, cause, 23) == 1.f);
    const SpeechCheck check{1.f, 1.f, 1.f, 5.f};
    const std::array factors{1.f, 2.f, 3.f, 4.f, 5.f};
    CHECK(check.Intimidate(24.f, 7, factors) == 0.f);
    CHECK(check.Intimidate(25.f, 4, factors) == 1.f);
}

TEST_CASE("Only filtered item matches select a watch for the dialogue quest", "[scripts]")
{
    ScriptCause cause{world};
    cause.line.info = 30;
    cause.line.quest = 40;
    NativeCall call;
    call.kind.task = NativeTask::Remove;
    CHECK(ScriptWatch::Quest(30, cause, call, ItemId{8}) == 40);
    CHECK_FALSE(ScriptWatch::Quest(30, cause, call, kGold));
    call.destination = 99;
    CHECK_FALSE(ScriptWatch::Quest(30, cause, call, ItemId{8}));
    const auto first = ScriptWatch::Select({}, 40, 1, false, true);
    CHECK(ScriptWatch::Select(first, 40, 2, true, true).slot == 1);
    CHECK(ScriptWatch::Select(first, 40, 3, false, true).slot == 3);
}

TEST_CASE("Suppression respects message ownership and marks only guest player placements", "[scripts]")
{
    CHECK(NativeRoute::Enter(NativeTask::Gift, false) == NativeEntry::Zero);
    CHECK(NativeRoute::Enter(NativeTask::Add, false) == NativeEntry::Original);
    auto view = Party();
    NativePlan plan;
    plan.suppress = true;
    CHECK(NativeRoute::Decide(view, {}, plan, 0x14, true, false, false).path == NativePath::Run);
    plan.cause.personal = true;
    CHECK(NativeRoute::Decide(view, {}, plan, 0x14, true, false, false).path == NativePath::Suppress);
    plan.suppress = false;
    CHECK_FALSE(NativeRoute::Decide(view, {}, plan, 0x14, false, true, false).place);
    view.local = guest;
    CHECK(NativeRoute::Decide(view, {}, plan, 0x14, false, true, false).place);
    CHECK_FALSE(NativeRoute::Decide(view, {}, plan, 0x22, false, true, false).place);
    CHECK(NativeRoute::Equip(true, false, true) == ArmorProbe::Ignore);
    CHECK(NativeRoute::Equip(true, true, true) == ArmorProbe::Dress);
    const ScriptCause cause{world, {{}, {}, guest, second}, -1, true};
    const ScriptInvocation invocation{std::make_shared<ScriptView>(view), cause};
    const ScriptPlacement actor{0x1234, 1, false, false, true};
    CHECK(invocation.Place(0x14, actor, 0));
    CHECK_FALSE(invocation.Place(0x14, actor, 12));
}

TEST_CASE("A pending story native pays rewards but cannot register timers or replay subgraphs", "[scripts]")
{
    NativeKind kind;
    kind.timer.action = Registration::Once;
    NativePlan plan;
    plan.task = NativeTask::Story;
    const auto pending = NativeResult{false, true}.Effects(plan, kind, true, 1, 0);
    CHECK(pending.grant);
    CHECK(pending.changed);
    CHECK_FALSE(pending.timer);
    CHECK_FALSE(pending.subgraph);
    const auto done = NativeResult{true}.Effects(plan, kind, true, 1, 0);
    CHECK(done.timer);
    CHECK(done.subgraph);
    CHECK_FALSE(NativeResult{}.Effects(plan, kind, true, 1, 0).grant);
}

TEST_CASE("An unknown camera repeats its previous answer and holds a pending phase", "[scripts]")
{
    const auto view = Party();
    CHECK(SightPoll::Registration(view, copy.form) == copy);
    CHECK(SightPoll::Check(view, 0, 0x123, 0x14).route == SightRoute::Party);
    CHECK(SightPoll::Check(view, 0, 0x123, 0x456).route == SightRoute::Original);
    CHECK(SightTransition::Decide({}, 0).temporary == 2);
    CHECK(SightTransition::Decide({}, 1).sees);
    CHECK_FALSE(SightTransition::Decide(false, 1).sees);
    const auto list = SightCondition::List(true, true, true);
    CHECK_FALSE(list.passed);
    CHECK(SightCondition::Phase(false, list.hold));
    CHECK_FALSE(SightPost::Finish(false, {}).pending);
    CHECK(SightPost::Finish(true, ScriptPost::Refused).answer == false);
    CHECK_FALSE(SightPost::Finish(true, ScriptPost::Replaced).answer);
}
