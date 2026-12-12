#include <fake/ConversationGames.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(ConversationGames, "The mirror arms one click even without a local voice",
                 "[dialogue][dialogue-race][req:features/dialogue:R5]")
{
    guest.Ask();
    Frame();
    REQUIRE(guest.menu.drawn.size() == 2);
    guest.menu.screen.highlight = 1;
    guest.menu.Elapse(375);
    SECTION("No local line")
    {
    }
    SECTION("A local line ends inside the lock")
    {
        guest.menu.VoiceEnded();
    }
    guest.menu.Elapse(374);
    CHECK_FALSE(guest.Click());
    guest.menu.Elapse(1);
    SECTION("A local line ends after the lock")
    {
        guest.menu.VoiceEnded();
    }
    SECTION("A new INFO for the same wording keeps the armed drawing")
    {
        home.menu.reading.lines[1].line.info = 90;
        Frame();
        CHECK(guest.menu.refills == 1);
        CHECK(guest.menu.screen.highlight == 1);
    }
    const auto info = home.menu.reading.lines[1].line.info;
    REQUIRE(guest.Click());
    CHECK_FALSE(guest.Click());
    CHECK_FALSE(guest.menu.screen.highlight);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().info == info);
    CHECK_FALSE(guest.Click());
}

TEST_CASE_METHOD(ConversationGames, "A changed row refills the movie and two clicks spend only one turn",
                 "[dialogue][dialogue-race][req:features/dialogue:R5]")
{
    home.Ask();
    guest.Ask();
    Frame();
    SECTION("The next INFO changes the words")
    {
        home.menu.reading.lines.back().line.text = "Sell";
    }
    SECTION("The next INFO changes the grey state")
    {
        home.menu.reading.lines.back().line.neverSaid = true;
    }
    guest.menu.Elapse(750);
    Frame();
    CHECK(guest.menu.refills == 2);
    CHECK_FALSE(guest.Click());
    const auto same = home.menu.reading.lines;
    home.menu.Elapse(750);
    guest.menu.Elapse(750);
    const auto spent = MakeVote(guest.Current(), second, DialogueAction::Pick, 1);
    REQUIRE(home.Click());
    REQUIRE(guest.Click(1));
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(guest.menu.answer == "Work?");
    CHECK(home.menu.drawn.empty());
    CHECK(guest.menu.drawn.empty());

    home.menu.reading.lines = same;
    Frame();
    guest.game.Conversations().Vote(spent);
    Frame();
    CHECK(home.menu.picks.size() == 1);
    REQUIRE(home.menu.drawn == guest.menu.drawn);
    REQUIRE(guest.menu.drawn.size() == 2);
    guest.menu.Elapse(750);
    REQUIRE(guest.Click(1));
    Frame();
    CHECK(home.menu.picks.size() == 2);
}

TEST_CASE_METHOD(ConversationGames, "A trader returns to the current list after each personal menu",
                 "[dialogue][barter][req:features/dialogue:R5][req:features/dialogue:E12]")
{
    const auto rows = home.menu.reading.lines;
    for (int visit = 1; visit <= 2; ++visit)
    {
        home.menu.reading.lines = rows;
        guest.Ask();
        Frame();
        guest.Press(DialogueAction::Pick, 1);
        Frame();
        REQUIRE(home.menu.picks.size() == static_cast<size_t>(visit));
        guest.menu.screen.otherMenu = true;
        Frame();
        REQUIRE_FALSE(guest.menu.screen.open);
        home.menu.reading.lines = {{ben, {31, 34, 12, "More?"}}};
        Frame();
        CHECK(guest.menu.drawn.empty());
        CHECK(guest.menu.screen.otherMenu);
        CHECK(guest.menu.closes == 0);
        CHECK(home.menu.reading.active);
        guest.menu.screen.otherMenu = false;
        Frame();
        REQUIRE(guest.menu.drawn.size() == 1);
        CHECK(guest.menu.drawn.front().line.topic == 31);
        CHECK(home.menu.starts.size() == static_cast<size_t>(visit));
        guest.Press(DialogueAction::Leave);
        Frame();
        CHECK_FALSE(home.menu.reading.active);
        CHECK_FALSE(guest.menu.screen.open);
    }
}

TEST_CASE_METHOD(ConversationGames, "A private alternative on the same topic refuses only the wrong picker",
                 "[dialogue][req:features/dialogue:R3][req:features/dialogue:R4]")
{
    home.menu.reading.lines.push_back({ana, {20, 24, 22, "My favour"}});
    home.Ask();
    guest.Ask();
    Frame();
    REQUIRE(home.menu.drawn.size() == 3);
    CHECK(home.menu.drawn == guest.menu.drawn);
    CHECK(home.menu.drawn[0].line.text == "Work?");
    CHECK(home.menu.drawn[1].line.text == "Trade [Ria]");
    CHECK(home.menu.drawn[2].line.text.starts_with("My favour ["));
    guest.Press(DialogueAction::Highlight, 2);
    Frame();
    guest.menu.Elapse(750);
    REQUIRE(guest.Click(2));
    Frame();
    CHECK(home.menu.picks.empty());
    CHECK(home.menu.drawn == guest.menu.drawn);
    CHECK(guest.menu.screen.highlight == 2);
    CHECK(host.Tools().DrainChat().empty());
    const auto refusal = guest.game.Tools().DrainChat();
    REQUIRE(refusal.size() == 1);
    CHECK(refusal.front().text == "Only the named player can say that.");
    home.Press(DialogueAction::Pick, 2);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().info == 24);
    CHECK(home.menu.picks.front().player == ana);
}

TEST_CASE_METHOD(ConversationGames, "Everyone sees the guest's words once and a new participant gets the second list",
                 "[dialogue][join][req:features/dialogue:R1][req:features/dialogue:R6]")
{
    JoinThird();
    guest.Ask();
    Frame();
    guest.Press(DialogueAction::Pick);
    Frame();
    for (auto* side : {&home, &guest, &witness})
        CHECK(side->game.Tools().DrainChat() == std::vector<ChatLine>{{ben, "Ria", "Work?"}});
    CHECK_FALSE(witness.menu.screen.open);
    home.menu.reading.lines = {{cy, {51, 52, 12, "Yes"}}};
    Frame();
    witness.Ask();
    Frame();
    REQUIRE(witness.menu.drawn == guest.menu.drawn);
    REQUIRE(witness.menu.drawn.size() == 1);
    CHECK(witness.menu.drawn.front().line.topic == 51);
    witness.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(home.menu.picks.size() == 2);
    CHECK(home.menu.picks.back().player == cy);
    CHECK(home.menu.starts.size() == 1);
    home.menu.reading.active = false;
    Frame();
    CHECK_FALSE(guest.menu.screen.open);
    CHECK_FALSE(witness.menu.screen.open);
}
