#include <array>
#include <catch2/catch.hpp>
#include <quests/rules/Journal.h>
#include <quests/rules/Story.h>

using namespace Coop;

TEST_CASE("A journal update replaces a due alias retry before another role can be installed", "[quests]")
{
    const QuestRole actor{2, RoleKind::Actor, {}, {SubjectId{7}, LifeId{1}}};
    WaitingRoles waiting{{21, {actor}}};
    const std::array pages{JournalPage{false, {QuestRecord{21}}}};
    const auto plan = CheckAliases(waiting, pages, 900, 900);
    CHECK(plan.superseded.contains(21));
    CHECK_FALSE(plan.next);
    waiting[22] = {actor};
    CHECK(CheckAliases(waiting, pages, 900, 900).next == 1150);
    CHECK(RetryRoles(false, waiting.at(22)).empty());
    CHECK(LookupRole(actor, actor.actor, nullptr).target.form == 0x14);
    CHECK(LookupRole(actor, {}, nullptr).step == AliasLookup::Missing);
    Representation read;
    read.record.actor.body = actor.actor;
    read.ready = true;
    read.binding = ActorKey{{}, actor.actor};
    CHECK(LookupRole(actor, {}, &read).step == AliasLookup::Locate);
    read.binding->body.life = LifeId{2};
    CHECK(LookupRole(actor, {}, &read).step == AliasLookup::Missing);
    CHECK(ShowRole(actor, LocatedRole{{5, 0}}).retry);
    CHECK(ShowRole(actor, {}).address == RoleAddress{});
    CHECK_FALSE(ReadRole(false, true, nullptr));
    CHECK(ReadRole(true, true, nullptr) == RoleAddress{});
    const AliasPromotion first{21, {22}};
    CHECK(HoldAlias(&first, 22).owner == 21);
    CHECK_FALSE(ReleaseAlias(first));
    CHECK(ReleaseAlias({21}));
}

TEST_CASE("A repeated live notice still publishes and a snapshot writes objectives quietly", "[quests]")
{
    const QuestRecord next{4};
    CHECK(RecordQuest(&next, next, false, false, false) == QuestEdit::Ignore);
    CHECK(RecordQuest(&next, next, true, false, false) == QuestEdit::Publish);
    CHECK(RecordQuest(nullptr, next, false, true, false) == QuestEdit::Baseline);
    CHECK(RecordQuest(nullptr, next, false, true, true) == QuestEdit::Remember);
    CHECK(CheckDynamicRoles(16, 500, true) == 1016);
    CHECK_FALSE(CheckDynamicRoles(16, 500, false));
    CHECK_FALSE(TrackRole({2, RoleKind::Reference, {0x14}}).watch);
    CHECK(TrackRole({2, RoleKind::Reference, {0xff000010}}).name);
    CHECK_FALSE(AcceptJournal(false, false, {false, {next}}));
    CHECK(AcceptJournal(false, false, {true, {next}}));
    CHECK_FALSE(AcceptJournal(true, true, {true, {next}}));
    CHECK_FALSE(OpenJournal(true, {}, 1, false));
    CHECK_FALSE(RestoreJournal({}, 1, false));
    const JournalObjective objective{2};
    CHECK(objective.Restore(1, true) == ObjectiveWrite::Direct);
    CHECK(objective.Restore(1, false) == ObjectiveWrite::Notify);
    CHECK(objective.Restore(1, false, true) == ObjectiveWrite::Direct);
    CHECK(objective.Restore(2, false, true) == ObjectiveWrite::Keep);
}

TEST_CASE("Story visits without a script view run only on the host", "[quests]")
{
    CHECK(BeginVisit(true, nullptr, {}, 0, nullptr, {}).choice.process);
    CHECK_FALSE(BeginVisit(false, nullptr, {}, 0, nullptr, {}).choice.process);
    CHECK_FALSE(QueueGuestStory(false, true));
    CHECK(QueueGuestStory(false, false));
    CHECK_FALSE(StorySchema{1, StorySource::Kill}.Forwardable());
    CHECK_FALSE(StorySchema{1, StorySource::QuestStart}.Forwardable());
    constexpr ActorLife actor{SubjectId{7}, LifeId{1}};
    CHECK_FALSE(SubmitDeed(actor, {}, {}));
    CHECK_FALSE(AcceptDeed(PlayerId{2}, PlayerId{2}, {actor, PlayerId{2}, true, true}, {actor, 1}));
    CHECK(RaiseStory({actor, 1}, {}) == DeedStep::Discard);
}
