#include <array>
#include <catch2/catch.hpp>
#include <copy/CopyTypes.h>
#include <dialogue/rules/Conversation.h>
#include <dialogue/rules/Menu.h>

using namespace Coop;
namespace
{
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife npc{SubjectId{11}, LifeId{2}}, hero{SubjectId{7}, LifeId{5}};
} // namespace

TEST_CASE("Only a living bound player contributes lines alongside the local player", "[dialogue]")
{
    CopyView view{WorldId{1}, host, host, hero};
    auto& other = view.actors[npc.actor];
    other.record.player = true;
    other.record.owner = guest;
    other.record.actor.body = npc;
    other.binding = ActorKey{view.world, npc};
    auto roster = DialogueRoster::Bind(view, {}, {});
    CHECK(roster.players.at(host) == hero);
    CHECK(roster.players.at(guest) == npc);
    CHECK(DialogueRoster::SuppressNpcDialogue(true, &roster, false, other.binding));
    CHECK_FALSE(DialogueRoster::SuppressNpcDialogue(false, &roster, false, other.binding));
    other.record.actor.state.dead = true;
    CHECK_FALSE(roster.Current(view, {}, {}));
    CHECK_FALSE(DialogueRoster::Bind(view, {}, {}).players.contains(guest));
    other.record.actor.state.dead = false;
    other.binding->body.life = LifeId{3};
    CHECK_FALSE(DialogueRoster::Bind(view, {}, {}).players.contains(guest));
}

TEST_CASE("A guest can ask for a new speaker while a current speaker accepts a join without another talk test",
          "[dialogue]")
{
    DialogueRoster roster{{}, guest, host, hero};
    TalkTarget actor{true};
    CHECK(TalkTarget::Decide(roster, npc, nullptr, &actor, true) == TalkActivation::Vote);
    actor.sneaking = true;
    CHECK(TalkTarget::Decide(roster, npc, nullptr, &actor, true) == TalkActivation::Native);
    roster.speaking = npc;
    CHECK(TalkTarget::Decide(roster, npc, nullptr) == TalkActivation::Vote);
    CHECK(DialogueWindow::Close(false, true, false, false) == DialogueClose::Leave);
    CHECK(DialogueWindow::Close(false, true, false, true) == DialogueClose::Consume);
    CHECK(DialogueWindow::Submit(false, false, false, true, false, true) == DialoguePress::Consume);
    CHECK(DialogueWindow::Selection(-1, false).step == DialoguePress::Native);
    CHECK(DialogueWindow::Selection(-1, true).step == DialoguePress::Consume);
}

TEST_CASE("End fragments keep the starting picker and mirror starts never run the script", "[dialogue]")
{
    const LineSource begun{{{}, npc, guest, hero, 3, 5}, {npc, 2, 7}};
    CHECK(LineRun::Enter(true, true, true, true) == LineStep::Suppress);
    CHECK(LineRun::Decide(1, 7, 5, 2, true, ActorMode::Local, nullptr, &begun).previous);
    CHECK_FALSE(LineRun::Decide(1, 7, 8, 2, true, ActorMode::Local, nullptr, &begun).previous);
    CHECK(LineRun::Decide(1, 7, 5, 2, true, ActorMode::Copy, nullptr, &begun).step == LineStep::Suppress);
    const std::array options{TopicOption{3, false}, TopicOption{5, true}};
    const auto build = TopicBuild::Candidates({3, 4, 5}, options, false);
    CHECK(build.topics == std::vector<uint32_t>{3, 4});
    CHECK(build.NeedsSeed(true, true, true));
    CHECK_FALSE(TopicBuild::KeepSpeaker(true, false, true, false));
    CHECK(TopicBuild::CheckList(true, true, false) == TopicList::Inspect);
    CHECK(TopicBuild::CheckList(true, true, false, false) == TopicList::Close);
}

TEST_CASE("A forced conversation adds a live arrival and retargets after a departure", "[dialogue]")
{
    const std::array party{Talker{host, hero}, Talker{guest}};
    const auto current = OpenConversation(ActionId{7}, {host, {DialogueAction::Force, hero, npc}}, party);
    CHECK(ArrivingTalker(current, PlayerId{3}, true) == DialogueArrival::Join);
    CHECK(ArrivingTalker(current, PlayerId{3}, false) == DialogueArrival::Notify);
    DialogueReading reading{true};
    reading.canSkip = true;
    reading.response = 3;
    const auto next = RefreshTalkers(current, std::span(party).last(1), reading, 3);
    REQUIRE(next);
    CHECK(next->retarget);
    CHECK_FALSE(next->canSkip);
    CHECK_FALSE(RefreshTalkers(current, {}, reading, {}));
    ActorFacts speaker{npc, host, false, true};
    CHECK(CheckSpeaker(current, speaker) == SpeakerStep::Refresh);
    const NpcSpeech words{npc, SpeechPart::Subtitle, "Listen."};
    CHECK(RelaySpeech(words, speaker, host, npc)->force);
    CHECK(SpeechCapture::Route(ActorMode::Copy, nullptr, false) == SpeechRoute::Suppress);
    CHECK(SpeechCapture::Play(ActorMode::Copy, false));
    CHECK_FALSE(SpeechCapture::Play(ActorMode::Copy, true));
    CHECK(CanHear(words.part, false, false));
    CHECK_FALSE(CanHear(SpeechPart::Voice, false, false));
    speaker.owner = guest;
    CHECK_FALSE(RelaySpeech(words, speaker, host, npc));
    CHECK_FALSE(SpeakerForVote({DialogueAction::Talk, hero, npc}, speaker, host));
}

TEST_CASE("A pending movie rearms after sixty updates and warns once on the third wait", "[dialogue]")
{
    DialogueMenuState menu;
    menu.waiting = 59;
    menu.pending = true;
    CHECK_FALSE(WaitForMenu(menu, {}, {}, MenuStep::Wait).pending);
    menu.waiting = 60;
    CHECK(WaitForMenu(menu, {}, {}, MenuStep::Dismiss).retry);
    menu.waiting = 179;
    CHECK(WaitForMenu(menu, {}, {}, MenuStep::Interrupt).warn);
    CHECK_FALSE(WaitForMenu(menu, {}, {}, MenuStep::Interrupt).retry);
    CHECK_FALSE(FollowDrawing(ActionId{4}, {}, {{}, 0, 2}));
    const std::array queue{NpcSpeech{npc, SpeechPart::Subtitle, "Hello"}};
    CHECK_FALSE(ReplaySubtitle({}, queue.front(), queue));
    CHECK(ReplaySubtitle({}, queue.front(), {}));
}
