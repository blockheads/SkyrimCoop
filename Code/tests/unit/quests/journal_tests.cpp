#include <catch2/catch.hpp>
#include <core/ReferenceTypes.h>
#include <limits>
#include <quests/rules/Journal.h>
#include <quests/rules/Story.h>

using namespace Coop;

TEST_CASE("Only a shared guest stage belongs to the host even when no journal item is playing", "[world][quests]")
{
    CHECK(DecideStage(false, true, false) == StageAction::Withhold);
    CHECK(DecideStage(false, true, true) == StageAction::Withhold);
    CHECK(DecideStage(true, true, false) == StageAction::Observe);
    CHECK(DecideStage(true, false, false) == StageAction::Vanilla);
    CHECK(DecideStage(false, false, false) == StageAction::Vanilla);
    // The callback must finish even after the input was withdrawn during a synchronous replay.
    CHECK(DecideStage(false, false, true) == StageAction::Withhold);
}

TEST_CASE("The save covers old entries but some roles and resets have no native change record", "[world][quests]")
{
    QuestRecord quest{77};
    CHECK(CatchUp(quest, 1, 0) == JournalCopy::None);
    CHECK(CatchUp(quest, 1, 3) == JournalCopy::None);
    CHECK(CatchUp(quest, 2, 0) == JournalCopy::WithLog); // reset between a load and the first scan
    CHECK(CatchUp(quest, 2, 3) == JournalCopy::State); // a reset before the native save
    CHECK(CatchUp(quest, 4, 3) == JournalCopy::WithLog);
    quest = {77, kQuestComplete, 20, {10, 20}};
    CHECK(CatchUp(quest, 2, 0) == JournalCopy::WithLog); // no known save
    CHECK(CatchUp(quest, 2, 3) == JournalCopy::None);
    quest.flags = kQuestRunning;
    // A loaded file predates the first journal scan. That scan may already contain a new stage.
    CHECK(CatchUp(quest, 1, 0) == JournalCopy::WithLog);
    CHECK(CatchUp(quest, 3, 3) == JournalCopy::None);
    quest.roles = {{3}};
    CHECK(CatchUp(quest, 3, 3) == JournalCopy::State);
    CHECK(CatchUp(quest, 4, 3) == JournalCopy::WithLog);
}

TEST_CASE("Quiet join copies only log entries missing from the transferred save", "[world][quests]")
{
    const JournalNotice first{123, 10, 2}, second{234, 30, 1};
    const std::array history{first, second, first};
    CHECK(MissingEntries(history, history).empty());
    CHECK((MissingEntries(std::array{first}, history) == std::vector{second, first}));
    CHECK_FALSE(ValidJournal({false, {}, {}, {first}}));
    CHECK_FALSE(ValidJournal({true, {}, {}, {{123, 10, 1, true}}}));
}

TEST_CASE("A live stage can start and stop in one frame and still write the journal",
          "[world][quests][req:party/the-partys:R1]")
{
    CHECK(BeginJournal(0, kQuestStarting, false).dialogue);
    CHECK(BeginJournal(kQuestComplete, kQuestRunning | kQuestStarting, false).dialogue);
    CHECK_FALSE(BeginJournal(kQuestRunning, kQuestRunning, true).dialogue);
    CHECK_FALSE(BeginJournal(kQuestRunning, 0, false).dialogue);
    CHECK_FALSE(BeginJournal(0, kQuestComplete | kQuestFailed, false).dialogue);
    CHECK_FALSE(BeginJournal(kQuestStarting, kQuestRunning, true).dialogue);
    CHECK_FALSE(BeginJournal(0x10, kQuestRunning, true).dialogue);
    CHECK(BeginJournal(0, kQuestComplete, true).flags == kQuestRunning);
    CHECK(BeginJournal(0, kQuestComplete, false).flags == 0);
    CHECK(FinishJournal(0, 0x42, false) == FinishNotice::Fail);
    CHECK(FinishJournal(0x42, 0x42, false) == FinishNotice::None);
    CHECK(FinishJournal(1, 3, false) == FinishNotice::Complete);
    CHECK(FinishJournal(1, 3, true) == FinishNotice::None);
    CHECK(FinishJournal(3, 1, false) == FinishNotice::None);
}

TEST_CASE("Quest roles never confuse a personal form number with a shared creation", "[world][quests]")
{
    constexpr uint32_t form = 0xff001234;
    const QuestRole here{3, RoleKind::Reference, {form}};
    const ActorLife actor{SubjectId{5}, LifeId{3}};
    CHECK(NameRole(here, {}, {form}).kind == RoleKind::Unshared);
    CHECK(NameRole(here, {}, {form, ActionId{5}}).target.birth == ActionId{5});
    CHECK(NameRole(here, actor, {}).actor == actor);
    CHECK(NameRole(here, actor, {}).target == ObjectId{});
    QuestRecord row{4, 1, 10, {10}, {{20, 3}}, {here}};
    CHECK_FALSE(ValidQuest(row));
    // An item created while the party plays goes by its drop. Nothing but a reference can be one.
    row.roles = {{3, RoleKind::Reference, {0, ActionId{5}}}};
    CHECK(ValidQuest(row));
    row.roles.front().kind = RoleKind::Location;
    CHECK_FALSE(ValidQuest(row));
    row.roles = {NameRole(here, actor, {}), {4, RoleKind::Location, {5}}};
    CHECK(ValidQuest(row));
    CHECK(ObjectiveIn(row, 20) == 3);
    CHECK(ObjectiveIn(row, 21) == 0);
    row.roles.push_back(row.roles.front());
    CHECK_FALSE(ValidQuest(row));
}

TEST_CASE("A reference role is newly filled when its address changes", "[world][quests]")
{
    const QuestRole here{3, RoleKind::Reference, {5}};
    const RoleAddress at{8}, moved{9};
    CHECK(NewlyFilled(here, at, nullptr));
    CHECK(NewlyFilled(here, at, &moved));
    CHECK_FALSE(NewlyFilled(here, at, &at));
    CHECK_FALSE(NewlyFilled(here, {}, &moved));
    CHECK_FALSE(NewlyFilled({3, RoleKind::Actor}, at, nullptr));
    CHECK_FALSE(NewlyFilled({3, RoleKind::Location}, at, nullptr));
}

TEST_CASE("Only a drop's id names the action that made it", "[world][quests]")
{
    CHECK(DropAction(DropId(ActionId{5})) == ActionId{5});
    CHECK(DropAction(ImageId(0xff000843)) == ActionId{});
    CHECK(DropAction(SubjectId{0x39656}) == ActionId{});
}

TEST_CASE("An objective is announced when its state changes here, but not by a snapshot", "[world][quests]")
{
    const QuestRecord row{4, 1, 10, {10}, {{20, 3}}};
    CHECK(StepObjective(row, 20, 1, false, false) == ObjectiveStep{3, true, false});
    CHECK(StepObjective(row, 20, 1, true, false) == ObjectiveStep{3, false, false});
    CHECK(StepObjective(row, 20, 3, true, false) == ObjectiveStep{3, false, false});
    CHECK(StepObjective(row, 20, 3, true, true) == ObjectiveStep{3, false, true}); // the same job again
    CHECK(StepObjective(row, 21, 0, true, true) == ObjectiveStep{0, false, false}); // never shown
}

TEST_CASE("A quest's words are shared without this game's own forms and checked on arrival", "[world][quests][text]")
{
    QuestRecord row{9, 1, 10};
    CHECK(ValidQuest(row));
    row.text = {1, {{4, 0x3ad52}}, {{0x25231, 2.f}}};
    CHECK(ValidQuest(row));
    const auto good = row.text;
    const auto refused = [&](auto aChange) {
        row.text = good;
        aChange(row.text);
        return !ValidQuest(row);
    };
    CHECK(refused([](QuestText& t) { t.instance = 0; }));
    CHECK(refused([](QuestText& t) { t.names.push_back({4, 0x3ad74}); }));
    CHECK(refused([](QuestText& t) { t.names.front().form = 0; }));
    CHECK(refused([](QuestText& t) { t.names.front().form = 0xff000843; }));
    CHECK(refused([](QuestText& t) { t.counts.push_back(t.counts.front()); }));
    CHECK(refused([](QuestText& t) { t.counts.front().global = 0; }));
    CHECK(refused([](QuestText& t) { t.counts.front().value = std::numeric_limits<float>::infinity(); }));

    auto mixed = good;
    mixed.names.push_back({5, 0xff000843});
    mixed.counts.push_back({0xff000844, 1.f});
    CHECK(ShareText(mixed) == good);

    // Skyrim marks no change for a new count, so the host's save can lack it.
    QuestRecord counted{9, 1, 10, {10}};
    CHECK(CatchUp(counted, 5, 6) == JournalCopy::None);
    counted.text = good;
    CHECK(CatchUp(counted, 5, 6) == JournalCopy::State);
}

TEST_CASE("Catch-up cannot request a notice or apply arbitrary flags", "[world][quests]")
{
    JournalPage page{false, {{9, 1, 10, {0, 10}}}, {{9, 10, 6}, {9, 10, 6}}};
    CHECK(ValidJournal(page));
    page.records.front().flags |= kQuestShown;
    CHECK(ValidJournal(page));
    page.snapshot = true;
    CHECK_FALSE(ValidJournal(page));
    page.notices.clear();
    page.records.front().flags |= 0x800;
    CHECK_FALSE(ValidJournal(page));
    page.records.front().flags = 1;
    page.records.front().done.push_back(1);
    CHECK_FALSE(ValidJournal(page));
    page.records.front().done.clear();
    page.notices.push_back({8, 10, 1});
    page.snapshot = false;
    CHECK_FALSE(ValidJournal(page));
}

TEST_CASE("Only the guest's current character can report its deed and no actor copy can report it again", "[story]")
{
    constexpr ActorLife body{SubjectId{8}, LifeId{2}};
    constexpr PlayerId guest{2};
    const ActorFacts player{body, guest, true, true};
    const ObservedStory arrival{{1, StorySource::Arrival, {StoryField::Handle, StoryField::Location,
                                                          StoryField::Location}}, {100, 0, 23}};
    std::array<StoryReference, 6> refs{};
    CHECK_FALSE(DescribeStory(arrival, body, refs));
    refs[0] = {42, true};
    CHECK_FALSE(DescribeStory(arrival, body, refs));
    refs[0] = {0x14, true};
    auto deed = DescribeStory(arrival, body, refs);
    REQUIRE(deed);
    CHECK(OwnsDeed(guest, player, *deed));
    CHECK_FALSE(OwnsDeed(PlayerId{3}, player, *deed));
    deed->player.life = LifeId{1};
    CHECK_FALSE(OwnsDeed(guest, player, *deed));
    deed->members[0] = {StoryKind::Reference, 4};
    CHECK_FALSE(FitsStory(arrival.schema, *deed));
    deed->members[0] = {StoryKind::Player};
    deed->members[1] = {StoryKind::Form, 0xff000005};
    CHECK_FALSE(FitsStory(arrival.schema, *deed));
    deed->members.pop_back();
    CHECK_FALSE(FitsStory(arrival.schema, *deed));
}

TEST_CASE("A story deed waits only for the matching copy of its living player", "[story][req:features/world:E5]")
{
    constexpr ActorLife body{SubjectId{8}, LifeId{2}};
    const StoryDeed deed{body, 1};
    ScriptMember member{PlayerId{2}, body, ActorKey{WorldId{7}, body, 42, 1}, 12};
    Representation actor{{}, member.copy, true};
    CHECK(DecideDeed(deed, nullptr, &actor, 0) == DeedStep::Discard);
    CHECK(DecideDeed(deed, &member, nullptr, 4999) == DeedStep::Wait);
    CHECK(DecideDeed(deed, &member, nullptr, 5000) == DeedStep::Discard);
    CHECK(DecideDeed(deed, &member, &actor, 5000) == DeedStep::Raise);
    CHECK(DecideDeed(deed, &member, &actor, 6000) == DeedStep::Raise);

    SECTION("The reference, handle and copy registration must all be usable")
    {
        actor.ready = false;
        CHECK(DecideDeed(deed, &member, &actor, 0) == DeedStep::Wait);
        actor.ready = true;
        ++actor.binding->registration;
        CHECK(DecideDeed(deed, &member, &actor, 0) == DeedStep::Wait);
        actor.binding = member.copy;
        member.handle = 0;
        CHECK(DecideDeed(deed, &member, &actor, 0) == DeedStep::Wait);
        member.handle = 12;
        actor.binding.reset();
        member.copy.reset();
        CHECK(DecideDeed(deed, &member, &actor, 0) == DeedStep::Wait);
    }
    SECTION("A replacement or death discards the deed immediately")
    {
        member.alive = false;
        CHECK(DecideDeed(deed, &member, &actor, 0) == DeedStep::Discard);
        member.alive = true;
        member.body.life = LifeId{3};
        CHECK(DecideDeed(deed, &member, &actor, 0) == DeedStep::Discard);
    }
}

TEST_CASE("A mod's integer, a workbench and a plugin item follow the registered schema",
          "[story][req:features/world:E5]")
{
    ObservedStory event{{10, StorySource::Ordinary, {StoryField::Handle, StoryField::Integer, StoryField::Form}},
                        {43, 27, 89}};
    std::array<StoryReference, 6> refs{};
    refs[0].form = 30;
    const auto deed = DescribeStory(event, {}, refs);
    REQUIRE(deed);
    CHECK((deed->members == std::vector<StoryMember>{{StoryKind::Reference, 30}, {StoryKind::Number, 27},
                                                     {StoryKind::Form, 89}}));
    refs[0].actor = true;
    CHECK_FALSE(DescribeStory(event, {}, refs)); // A different game's actor cannot stand in for a workbench.
    refs[0].actor = false;
    event.schema.source = StorySource::QuestStart;
    CHECK_FALSE(DescribeStory(event, {}, refs));
    event.schema.source = StorySource::Kill;
    CHECK_FALSE(DescribeStory(event, {}, refs));
    event.schema.source = StorySource::Ordinary;
    event.schema.fields[1] = StoryField::Form;
    CHECK_FALSE(FitsStory(event.schema, *deed));
}

TEST_CASE("Native story events align pointers after each narrow field", "[story]")
{
    constexpr std::array fields{StoryField::Handle, StoryField::Location, StoryField::Integer, StoryField::Handle,
                                StoryField::Keyword};
    constexpr std::array<uint64_t, 5> values{1, 0x200000001, 3, 4, 5};
    const auto raw = PackStory(fields, values);
    REQUIRE(raw);
    CHECK((*raw == StoryBuffer{1, 0x200000001, 0x400000003, 5}));
    CHECK_FALSE(PackStory(fields, std::span(values).first<4>()));
    CHECK_FALSE(PackStory(std::array{StoryField::Handle}, std::array<uint64_t, 1>{0x100000000}));
}

TEST_CASE("A resumed story event is bound to the same life and native handle", "[story]")
{
    const PlayerId here{2}, guest{3};
    constexpr ActorLife actor{SubjectId{8}, LifeId{7}};
    ScriptView view{WorldId{1}, here, here, {{here}, {guest, actor, ActorKey{WorldId{1}, actor, 4}, 45}}};
    const StoryVisit visit{12, StorySource::Arrival, 45, 1};
    const StoryTicket raised{guest, actor, 45};
    CHECK_FALSE(DecideVisit(view, visit, 11, nullptr).process);
    const auto verdict = DecideVisit(view, visit, 11, &raised);
    REQUIRE(verdict.process);
    REQUIRE(verdict.cause);
    CHECK(verdict.cause->line.character == actor);
    view.party.back().handle = 99;
    CHECK_FALSE(DecideVisit(view, visit, 11, &raised).process);
    view.party.back().handle = 45;
    view.party.back().body.life = LifeId{8};
    CHECK_FALSE(DecideVisit(view, visit, 11, &raised).process);
    view.local = guest;
    CHECK_FALSE(DecideVisit(view, visit, 11, nullptr).process);
}

TEST_CASE("Arrivals count once until the last player leaves", "[story][arrivals]")
{
    PartyLocations places;
    CHECK(places.Enter(PlayerId{2}, 1));
    CHECK_FALSE(places.Enter(PlayerId{1}, 1));
    CHECK(places.Enter(PlayerId{2}, 2));
    CHECK_FALSE(places.Enter(PlayerId{2}, 1));
    places.occupied.erase(PlayerId{1});
    CHECK(places.Enter(PlayerId{2}, 2));
    CHECK(places.Enter(PlayerId{3}, 1));
    CHECK(places.Enter(PlayerId{3}, 0));
    CHECK(places.Enter(PlayerId{1}, 1));
}

TEST_CASE("A conditional alias fill skips both the local player and any player copy", "[world][quests]")
{
    CHECK(AliasFillCandidate(false, false));
    CHECK_FALSE(AliasFillCandidate(true, false));
    CHECK_FALSE(AliasFillCandidate(false, true));
    CHECK_FALSE(AliasFillCandidate(true, true));
}
