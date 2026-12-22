#include <catch2/catch.hpp>
#include <dialogue/rules/Conversation.h>
#include <dialogue/rules/Intercept.h>
#include <dialogue/rules/Lines.h>
#include <dialogue/rules/Menu.h>

using namespace Coop;

namespace
{
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife first{SubjectId{10}, LifeId{1}}, second{SubjectId{20}, LifeId{1}}, npc{SubjectId{30}, LifeId{1}};
const std::vector<Talker> party{{host, first, "Ana", 20.f}, {guest, second, "Ben", 10.f}};
const std::vector<LineForPlayer> offers{{host, {1, 11, 100, "Yes"}}, {guest, {1, 12, 100, "Yes"}},
                                        {guest, {2, 21, 200, "Trade"}}};
Conversation Talking()
{
    Conversation current{{ActionId{7}, 1, 1, 2}, npc};
    current.participants = {host, guest};
    for (const auto& row : MergeLines(party, offers))
        current.rows.push_back(row.display);
    return current;
}
} // namespace

TEST_CASE("The same displayed topic can say a different INFO for each character", "[dialogue][req:features/dialogue:R3]")
{
    const auto rows = MergeLines(party, offers);
    const auto current = Talking();
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].display.line.text == "Yes");
    CHECK(rows[1].display.line.text == "Trade [Ben]");
    const auto judge = [&](PlayerId aPlayer, ActorLife aBody, uint32_t aRow) {
        const auto vote = MakeVote(current, aBody, DialogueAction::Pick, aRow);
        return DecideVote(current, rows, {aPlayer, vote}, party, host, true, true);
    };
    CHECK(judge(guest, second, 0).line == offers[1].line);
    CHECK(judge(host, first, 0).line == offers[0].line);
    CHECK(judge(host, first, 1).result == VoteResult::Private);
    CHECK(judge(host, second, 0).result == VoteResult::Ignore);
    CHECK(judge(guest, second, 5).result == VoteResult::Restore);
}

TEST_CASE("A restricted topic names both eligible players once and keeps their separate lines",
          "[dialogue][req:features/dialogue:R4]")
{
    auto three = party;
    three.push_back({PlayerId{3}, {SubjectId{40}, LifeId{1}}, "Cy", 15.f});
    auto repeated = offers;
    repeated.push_back(offers.front());
    const auto rows = MergeLines(three, repeated);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].display.line.text == "Yes [Ana, Ben]");
    CHECK(rows[0].display.eligible == std::vector{host, guest});
    CHECK(rows[0].lines == std::vector{offers[0].line, offers[1].line});
}

TEST_CASE("A click names its life, conversation, step, list and topic", "[dialogue][req:features/dialogue:R5]")
{
    const auto rows = MergeLines(party, offers);
    auto current = Talking();
    auto vote = MakeVote(current, second, DialogueAction::Pick);
    const auto allowed = [&] { return DecideVote(current, rows, {guest, vote}, party, host, true, true).result; };
    CHECK(allowed() == VoteResult::Pick);
    SECTION("A new actor with the same id") { current.speaker.life = LifeId{2}; }
    SECTION("A new conversation") { vote.turn.conversation = ActionId{8}; }
    SECTION("An earlier list") { ++current.turn.list; }
    SECTION("An earlier step") { ++current.turn.step; }
    SECTION("A different topic") { ++vote.topic; }
    SECTION("A spectator") { current.participants.pop_back(); }
    SECTION("A forged forced start") { vote.action = DialogueAction::Force; }
    SECTION("A skip for the previous response")
    {
        vote.action = DialogueAction::Skip;
        CHECK(allowed() == VoteResult::Skip);
        ++current.turn.response;
    }
    CHECK(allowed() != VoteResult::Pick);
    CHECK(allowed() != VoteResult::Skip);
    CHECK(allowed() != VoteResult::Start);
    CHECK(allowed() != VoteResult::Force);
}

TEST_CASE("The nearest living participant serves until a claim replaces them", "[dialogue][req:features/dialogue:R7]")
{
    auto current = Talking();
    CHECK(AnswerTo(party, current, host) == guest);
    current.target = host;
    CHECK(AnswerTo(party, current, host) == host);
    current.participants = {guest};
    CHECK(AnswerTo(party, current, host) == guest);
    current.participants.clear();
    CHECK(AnswerTo(party, current, host) == PlayerId{});
}

TEST_CASE("An INFO roll changes authority without restarting the visible pick lock", "[dialogue][req:features/dialogue:R4]")
{
    auto current = Talking();
    auto changed = current.rows;
    ++changed.front().line.info;
    CHECK(SameDrawing(current.rows, changed));
    changed.front().line.neverSaid = true;
    CHECK_FALSE(SameDrawing(current.rows, changed));
    current.highlight = 1;
    auto rows = MergeLines(party, offers);
    rows.pop_back();
    CHECK(KeepHighlight(current, rows) == 0);
    DialogueMenuState menu{.drawn = current.turn, .selected = 0, .shared = 1};
    DialogueScreen screen{true, false, true, 1};
    CHECK(DecideHighlight(menu, current, screen) == HighlightStep::Ignore);
    menu.quiet = 1; // A rollover can arrive one frame after the cursor moved.
    CHECK(DecideHighlight(menu, current, screen) == HighlightStep::Ignore);
    menu.quiet = 2;
    CHECK(DecideHighlight(menu, current, screen) == HighlightStep::Share);
    screen.cursor = std::pair{42.f, 77.f};
    CHECK(DecideHighlight(menu, current, screen) == HighlightStep::Ignore);
}

TEST_CASE("Only a valid forced greeting from the host interrupts everyone's menus",
          "[dialogue][force-greet][req:features/dialogue:R8]")
{
    const DialogueVote greet{DialogueAction::Force, first, npc};
    auto active = Talking();
    active.forced = true;
    CHECK(DecideVote(active, {}, {host, greet}, party, host, true, false).result == VoteResult::Ignore);
    CHECK(DecideVote({}, {}, {host, greet}, party, host, true, false).result == VoteResult::Force);
    CHECK(DecideVote({}, {}, {guest, greet}, party, host, true, false).result == VoteResult::Ignore);
    CHECK(DecideVote({}, {}, {host, greet}, party, host, false, false).result == VoteResult::Ignore);
    CHECK(DecideVote({}, {}, {host, greet}, {}, host, true, false).result == VoteResult::Ignore);
    CHECK(DecideVote({}, {}, {host, {DialogueAction::Talk, first, npc}}, party, host, true, false).result ==
          VoteResult::Start);
}

TEST_CASE("Forced closure precedes the first display only", "[dialogue][force-greet][req:features/dialogue:R8]")
{
    auto current = Talking();
    current.forced = true;
    DialogueMenuState menu;
    DialogueScreen screen{false, true};
    CHECK(DecideMenu(menu, current, screen, guest) == MenuStep::Interrupt);
    screen.otherMenu = false;
    CHECK(DecideMenu(menu, current, screen, guest) == MenuStep::Open);
    menu.interrupted = menu.opened = current.turn.conversation;
    screen = {true, true};
    CHECK(DecideMenu(menu, current, screen, guest) == MenuStep::Suspend);
    CHECK(DecideMenu(menu, {}, screen, guest) == MenuStep::Hide);
}

TEST_CASE("A lesson holds the dialogue menu until the talk ends or a new greeting comes", "[dialogue][training]")
{
    auto current = Talking();
    current.forced = true;
    DialogueMenuState menu;
    menu.interrupted = menu.opened = current.turn.conversation;
    DialogueScreen screen{true, true};
    screen.training = true;
    CHECK(DecideMenu(menu, current, screen, guest) == MenuStep::Hold);
    CHECK(DecideMenu(menu, {}, screen, guest) == MenuStep::Hide);
    menu.interrupted = {}; // A new forced greeting takes the screen from a lesson too.
    CHECK(DecideMenu(menu, current, screen, guest) == MenuStep::Interrupt);
}

TEST_CASE("Lines are offered until the player has choices, and again while they are shown",
          "[dialogue][req:features/dialogue:R8]")
{
    CHECK(OfferLines({.active = true}));
    CHECK_FALSE(OfferLines({.active = true, .choices = true}));
    CHECK(OfferLines({.active = true, .choices = true, .shown = true}));
    CHECK_FALSE(OfferLines({.active = true, .choices = true, .goodbye = true, .shown = true}));
    CHECK_FALSE(OfferLines({.active = true, .continued = true}));
    CHECK(OfferLines({.active = true, .continued = true, .shown = true}));
}

TEST_CASE("Only engine voice names travel to the audio player", "[dialogue][voice]")
{
    CHECK(ValidSpeech({npc, SpeechPart::Voice, "Data\\Sound\\Voice\\Skyrim.esm\\Guard\\hello.wav"}));
    CHECK_FALSE(ValidSpeech({npc, SpeechPart::Voice, "Data\\Sound\\Voice\\..\\bad.wav"}));
    CHECK_FALSE(ValidSpeech({npc, SpeechPart::Voice, "C:\\voice.wav"}));
    CHECK_FALSE(ValidSpeech({npc, SpeechPart::Subtitle, std::string(kDialogueText + 1, 'x')}));
}

TEST_CASE("Only the host may forward a forced greeting, and a talker must be a known NPC",
          "[dialogue][force-greet][req:features/dialogue:R1]")
{
    CHECK(DecideTalk(true, false, false, false, true) == TalkPress::Ask);
    CHECK(DecideTalk(true, true, true, false, true) == TalkPress::Force);
    CHECK(DecideTalk(true, false, true, false, true) == TalkPress::Consume);
    CHECK(DecideTalk(true, true, false, true, true) == TalkPress::Consume);
    CHECK(DecideTalk(true, true, false, false, false) == TalkPress::Consume);
    CHECK(DecideTalk(false, true, false, false, true) == TalkPress::Consume);
    CHECK(TurnForSpeaker(false, true, true));
    CHECK_FALSE(TurnForSpeaker(false, true, false));
    CHECK_FALSE(TurnForSpeaker(true, true, true));
    CHECK_FALSE(TurnForSpeaker(false, false, true));
    CHECK(CloseForDialogue("BarterMenu", false) == WindowClose::ForceHide);
    CHECK(CloseForDialogue("Custom shop", true) == WindowClose::ForceHide);
    CHECK(CloseForDialogue("HUD Menu", true) == WindowClose::Keep);
    CHECK(CloseForDialogue("Loading Menu", true) == WindowClose::Keep);
    CHECK(CloseForDialogue("GiftMenu", true) == WindowClose::Hide);
    CHECK(CloseForDialogue("GiftMenu", false) == WindowClose::Hide);
}

TEST_CASE("Only a hidden active conversation releases the native look limit", "[dialogue][req:features/dialogue:R1]")
{
    constexpr ActionId live{7};
    CHECK(FreeLookForWitness(true, live, {}));
    CHECK(FreeLookForWitness(true, live, ActionId{6}));
    CHECK_FALSE(FreeLookForWitness(true, live, live));
    CHECK_FALSE(FreeLookForWitness(false, live, {}));
    CHECK_FALSE(FreeLookForWitness(true, {}, {}));
}

TEST_CASE("A live guest mirror holds native topic builds after start", "[dialogue][req:features/dialogue:R4]")
{
    CHECK(DecideBuild(true, true, true, false) == BuildAction::SeedMirror);
    CHECK(DecideBuild(true, false, true, false) == BuildAction::HoldMirror);
    CHECK(DecideBuild(true, false, false, true) == BuildAction::CollectHost);
    CHECK(DecideBuild(true, true, false, true) == BuildAction::CollectHost);
    CHECK(DecideBuild(true, false, false, false) == BuildAction::Native);
    CHECK(DecideBuild(false, false, true, false) == BuildAction::Native);
    CHECK(DecideBuild(false, true, true, false) == BuildAction::Native);
}
