#include <Messages/ConversationMessages.h>
#include <Wire/NotifyMessageFactory.h>
#include <algorithm>
#include <fake/ConversationGames.h>
#include <fake/SaveGames.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr ActorLife shopkeeper{SubjectId{0x1012345679}, LifeId{43}};
const NpcSpeech answer{guard, SpeechPart::Voice, "Data\\Sound\\Voice\\Skyrim.esm\\Guard\\answer.fuz"};
} // namespace

TEST_CASE_METHOD(ConversationGames, "An old list, highlight, pick and close cannot overwrite another conversation",
                 "[dialogue][dialogue-race][req:features/dialogue:R5]")
{
    host.Actors().Report(Dressed(shopkeeper));
    Frame();
    std::vector<std::string> delayed;
    const auto copyTraffic = [&] {
        Frame(1);
        for (auto& packet : host.Outgoing())
        {
            delayed.push_back(packet.bytes);
            guest.game.Bind(ana).Receive(std::move(packet.bytes));
        }
        Frame();
    };
    guest.Ask();
    copyTraffic();
    guest.Press(DialogueAction::Highlight, 1);
    copyTraffic();
    const auto rows = home.menu.reading.lines;
    guest.Press(DialogueAction::Pick);
    copyTraffic();
    guest.Press(DialogueAction::Leave);
    copyTraffic();
    REQUIRE(delayed.size() >= 4);
    home.menu.reading.lines = rows;
    guest.Ask(shopkeeper);
    Frame();
    const auto current = guest.Current();
    REQUIRE(current.speaker == shopkeeper);
    const auto fills = guest.menu.refills;
    for (const auto& packet : delayed)
    {
        guest.game.Bind(ana).Receive(packet);
        Frame();
        REQUIRE(guest.Current() == current);
        CHECK(guest.menu.display.speaker == shopkeeper);
        CHECK(guest.menu.screen.open);
        CHECK(guest.menu.drawn == current.rows);
        CHECK(guest.menu.screen.highlight == 0);
        CHECK(guest.menu.refills == fills);
    }
}

TEST_CASE_METHOD(ConversationGames, "Successive wheel steps stay ahead of their echoes",
                 "[dialogue][dialogue-race][req:features/dialogue:R4]")
{
    home.menu.reading.lines.push_back({ben, {31, 32, 33, "Third"}});
    home.menu.reading.lines.push_back({ben, {41, 42, 43, "Fourth"}});
    guest.Ask();
    home.Ask();
    Frame(9);
    // One guest frame for each key. Deliver only one key to the host per round trip.
    std::vector<std::vector<Packet>> moves;
    for (const auto row : {1u, 2u, 3u})
    {
        guest.menu.screen.highlight = row;
        guest.game.UpdateAt(0);
        guest.game.BetweenFrames();
        REQUIRE(guest.menu.screen.highlight == row);
        moves.push_back(guest.game.Outgoing());
        REQUIRE_FALSE(moves.back().empty());
    }
    for (auto& step : moves)
    {
        for (auto& packet : step)
            host.Bind(ben).Receive(std::move(packet.bytes));
        Frame();
        CHECK(guest.menu.screen.highlight == 3);
    }
    CHECK(home.menu.screen.highlight == 3);
    CHECK(guest.Current().highlight == 3);
}

TEST_CASE_METHOD(ConversationGames, "A resting cursor cannot vote when the party scrolls or a third menu opens",
                 "[dialogue][dialogue-race][req:features/dialogue:R4]")
{
    JoinThird();
    home.menu.reading.lines.push_back({ben, {31, 32, 33, "Third"}});
    guest.Ask();
    home.Ask();
    Frame(9);
    home.menu.Hover(11.f, 2);
    Frame();
    witness.Ask();
    Frame(9);
    CHECK(home.menu.screen.highlight == 2);
    CHECK(guest.menu.screen.highlight == 0);
    CHECK(witness.menu.screen.highlight == 0);
    guest.menu.screen.highlight = 1;
    Frame();
    home.menu.Hover(11.f, 2);
    Frame();
    CHECK(home.menu.screen.highlight == 1);
    CHECK(witness.menu.screen.highlight == 1);
    home.menu.Hover(15.f, 2);
    Frame();
    CHECK(home.menu.screen.highlight == 2);
    CHECK(guest.menu.screen.highlight == 1);
    witness.Press(DialogueAction::Leave);
    Frame();
    witness.Ask();
    Frame();
    CHECK(witness.menu.screen.highlight == 1);
    guest.menu.screen.highlight = 0;
    witness.menu.screen.highlight = 2;
    Frame(9);
    CHECK(home.Current().highlightChange == 3);
    CHECK(home.menu.screen.highlight == guest.menu.screen.highlight);
    CHECK(home.menu.screen.highlight == witness.menu.screen.highlight);
    CHECK(home.menu.screen.highlight == home.Current().highlight);
}

TEST_CASE_METHOD(ConversationGames, "Only the host supplies the guard's greeting and reply to a guest's choice",
                 "[dialogue][voice][req:general/same-on-every-game:R5]")
{
    JoinThird();
    const NpcSpeech greeting{guard, SpeechPart::Voice, "Data\\Sound\\Voice\\Skyrim.esm\\Guard\\hello.wav"};
    guest.game.Spoken(answer); // The guest's copy spoke out of turn.
    host.Spoken(greeting);
    Frame();
    for (const auto* side : {&guest, &witness})
        REQUIRE(side->menu.heard == std::vector<NpcSpeech>{greeting});

    // Same topic and wording, different INFO on the host for this picker.
    home.menu.reading.lines[1].line.info = 90;
    home.menu.onSay = [&](const LineCause& line) {
        CHECK(line.player == ben);
        CHECK(line.info == 90);
        host.Spoken(answer);
    };
    guest.Ask();
    Frame();
    guest.Press(DialogueAction::Pick);
    Frame();
    CHECK(home.menu.picks.size() == 1);
    CHECK(home.menu.heard.empty());
    for (const auto* side : {&guest, &witness})
    {
        CHECK(side->menu.picks.empty());
        CHECK(side->menu.heard == std::vector<NpcSpeech>{greeting, answer});
    }
}

TEST_CASE_METHOD(ConversationGames, "A guest coming back to the answer sees its subtitle and hears the voice once",
                 "[dialogue][voice][dialogue-race][req:features/dialogue:R1][req:features/dialogue:R6]"
                 "[req:general/once:R2]")
{
    JoinThird();
    home.Ask();
    guest.Ask();
    Frame();
    home.Press(DialogueAction::Pick);
    Frame();
    host.Spoken(answer);
    host.Spoken({guard, SpeechPart::Subtitle, "My answer."});
    Frame();
    const NpcSpeech text{guard, SpeechPart::Subtitle, "My answer.", true};
    REQUIRE(guest.menu.heard == std::vector<NpcSpeech>{answer, text});
    guest.Press(DialogueAction::Leave);
    Frame();
    REQUIRE_FALSE(guest.menu.screen.open);
    SECTION("The NPC is still speaking")
    {
        guest.Ask();
        Frame();
        CHECK(guest.menu.heard == std::vector<NpcSpeech>{answer, text, text});
    }
    SECTION("Another response has begun")
    {
        ++home.menu.reading.response;
        guest.Ask();
        Frame();
        CHECK(guest.menu.heard == std::vector<NpcSpeech>{answer, text});
    }
    CHECK(guest.menu.answer == "Work?");
    guest.Press(DialogueAction::Leave);
    Frame();
    CHECK_FALSE(guest.menu.screen.open);
    CHECK(witness.menu.heard == std::vector<NpcSpeech>{answer, text});
    CHECK(home.menu.heard.empty());
    CHECK(home.menu.picks.size() == 1);
    CHECK(home.menu.skips == 0);
    CHECK(home.menu.reading.active);
}

TEST_CASE_METHOD(ConversationGames, "A guest reasking alone during the last answer never layers voices",
                 "[dialogue][voice][dialogue-race][req:features/dialogue:R6]")
{
    guest.Ask();
    Frame();
    guest.Press(DialogueAction::Pick);
    Frame();
    host.Spoken(answer);
    Frame();
    guest.Press(DialogueAction::Leave);
    Frame();
    REQUIRE_FALSE(home.menu.reading.active);
    guest.Ask();
    Frame();
    CHECK(guest.menu.screen.open);
    CHECK(guest.menu.heard == std::vector<NpcSpeech>{answer});
}

TEST_CASE_METHOD(ConversationGames, "Late menus get the pick while the answer runs and the next choices together",
                 "[dialogue][voice][dialogue-race][req:features/dialogue:R1]")
{
    JoinThird();
    home.Ask();
    Frame();
    home.Press(DialogueAction::Pick);
    guest.Ask();
    Frame();
    REQUIRE(guest.menu.answer == home.menu.answer);
    host.Spoken(answer);
    Frame();
    witness.Ask();
    Frame();
    for (const auto* side : {&guest, &witness})
    {
        CHECK(side->menu.answer == "Work?");
        CHECK(side->menu.drawn.empty());
        CHECK(side->menu.heard == std::vector<NpcSpeech>{answer});
    }
    guest.Press(DialogueAction::Leave);
    Frame();
    CHECK_FALSE(guest.menu.screen.open);
    CHECK(home.menu.skips == 0);
    home.menu.reading.lines = {{cy, {21, 22, 23, "More?"}}};
    Frame();
    CHECK(home.menu.drawn == witness.menu.drawn);
    REQUIRE(witness.menu.drawn.size() == 1);
    CHECK(witness.menu.drawn.front().line.topic == 21);
}

TEST_CASE_METHOD(ConversationGames, "A fight prevents both starts and a lost speaker ends even a pending answer",
                 "[dialogue][ai][req:features/dialogue:R5]")
{
    home.menu.fighting = true;
    guest.Ask();
    home.Ask();
    Frame();
    REQUIRE(home.menu.starts.empty());
    CHECK_FALSE(guest.menu.screen.open);
    CHECK_FALSE(home.menu.screen.open);
    home.menu.fighting = false;
    guest.Ask();
    home.Ask();
    Frame();
    guest.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(guest.menu.answer == "Work?");
    SECTION("Quest deletion")
    {
        host.Actors().RetireNpc(guard);
    }
    SECTION("Combat")
    {
        home.menu.fighting = true;
    }
    SECTION("Death")
    {
        auto dead = Dressed(guard);
        dead.state.dead = true;
        host.Actors().Report(dead);
    }
    Frame();
    CHECK_FALSE(home.menu.screen.open);
    CHECK_FALSE(guest.menu.screen.open);
    CHECK(guest.Current() == Conversation{});
    CHECK(home.menu.looking == PlayerId{});
}

TEST_CASE("A disconnect closes the mirror even if its speaker just lost its handle",
          "[dialogue][join][dialogue-race][req:features/dialogue:R5]")
{
    TalkGame home{ana, first};
    auto& host = home.game;
    FakeConversation menu;
    FakeInventory bag;
    FakeCopies copies;
    {
        Game away(world, ben, ana, second, {.inventory = bag, .copies = &copies, .dialogue = &menu});
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}));
        host.Actors().Report(Dressed(guard));
        const auto settle = [&] {
            for (int i = 0; i < 10; ++i)
            {
                for (auto& packet : away.Outgoing())
                    host.Bind(ben).Receive(std::move(packet.bytes));
                host.UpdateAt(0);
                for (auto& packet : host.Outgoing())
                    away.Bind(ana).Receive(std::move(packet.bytes));
                away.UpdateAt(0);
                host.BetweenFrames();
                away.BetweenFrames();
            }
        };
        settle();
        REQUIRE(copies.actors.contains(guard.actor));
        away.Conversations().Vote({DialogueAction::Talk, second, guard});
        settle();
        REQUIRE(menu.screen.open);
        REQUIRE(menu.display.speaker == guard);
        SECTION("Live copy")
        {
        }
        SECTION("Lost process")
        {
            copies.actors.at(guard.actor).process = false;
        }
        SECTION("Freed handle")
        {
            copies.actors.erase(guard.actor);
        }
        host.Leave(ben);
        // NetworkGame releases native world state before destroying the session.
        REQUIRE(away.ReleaseWorld());
        CHECK_FALSE(menu.screen.open);
        CHECK(copies.actors.empty());
    }
    CHECK_FALSE(menu.screen.open);
    CHECK(menu.display.speaker == ActorLife{});
    CHECK(copies.actors.empty());
    host.UpdateAt(0);
    host.BetweenFrames();
    CHECK_FALSE(home.menu.reading.active);
}

TEST_CASE("A host load restarts conversation ordering on the same authenticated connection",
          "[dialogue][dialogue-race][load][join][req:features/session:R3][req:features/dialogue:R1]")
{
    FakeConversation talk, mirror;
    SaveGames games{{.dialogue = &talk}, {.dialogue = &mirror}};
    const auto save = games.SaveNow();
    games.Arrive();
    auto& guest = games.guest;
    const auto wire = guest.Bind(ana);
    const auto ask = [&] {
        games.host.Actors().Report(Dressed(guard));
        games.Frame(8);
        guest.Conversations().Vote({DialogueAction::Talk, second, guard});
        games.Frame();
    };
    const auto deliver = [&](std::string& aCopy) {
        ActionId revision{};
        for (auto& packet : games.host.Outgoing())
        {
            Wire::Buffer::Reader in(packet.bytes);
            WorldId stamp{};
            Wire::Read(in, stamp);
            const auto message = NotifyMessageFactory{}.Extract(in);
            REQUIRE(message);
            if (const auto* update = MessageAs<NotifyConversation>(*message))
            {
                revision = update->revision;
                aCopy = packet.bytes;
            }
            wire.Receive(std::move(packet.bytes));
        }
        games.Frame(6);
        return revision;
    };
    ask();
    games.Frame(6);
    REQUIRE(mirror.screen.open);
    for (unsigned i = 0; i < 32; ++i)
    {
        guest.Conversations().Vote(MakeVote(guest.Conversations().Current(), second, DialogueAction::Highlight, i % 2));
        games.Frame();
    }
    guest.Conversations().Vote(MakeVote(guest.Conversations().Current(), second, DialogueAction::Leave));
    games.Frame();
    std::string close;
    const auto old = deliver(close);
    REQUIRE(old != ActionId{});
    REQUIRE_FALSE(mirror.screen.open);
    games.Resume(rewindWorld, save);
    games.Frame(24);
    REQUIRE(guest.World() == rewindWorld);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    ask();
    std::string open;
    const auto fresh = deliver(open);
    REQUIRE(fresh != ActionId{});
    CHECK(fresh < old);
    REQUIRE(mirror.screen.open);
    wire.Receive(close);
    games.Frame(5);
    REQUIRE(mirror.drawn.size() == 2);
    guest.Conversations().Vote(MakeVote(guest.Conversations().Current(), second, DialogueAction::Pick));
    games.Frame(5);
    REQUIRE(talk.picks.size() == 1);
    CHECK(talk.picks.front().player == ben);
    CHECK(mirror.answer == "Work?");
}

TEST_CASE_METHOD(ConversationGames, "Skipping an answer stops it on both games unless the next response already began",
                 "[dialogue][dialogue-race][voice][req:features/dialogue:R5]")
{
    home.menu.onSkip = [&] { home.menu.reading.lines = {{ana, {41, 42, 13, "More?"}}}; };
    guest.Ask();
    Frame();
    guest.Press(DialogueAction::Pick);
    Frame();
    CHECK_FALSE(home.menu.screen.open);
    CHECK(guest.menu.drawn.empty());
    guest.Press(DialogueAction::Skip);
    Frame();
    REQUIRE(home.menu.skips == 1);
    REQUIRE(guest.menu.heard.size() == 1);
    CHECK(guest.menu.heard.back().part == SpeechPart::Stop);
    REQUIRE(guest.menu.drawn.size() == 1);
    CHECK(guest.menu.drawn.front().line.text.starts_with("More?"));

    home.Ask();
    Frame();
    home.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(home.menu.picks.size() == 2);
    SECTION("The host presses through the second answer")
    {
        home.Press(DialogueAction::Skip);
        Frame();
        CHECK(home.menu.skips == 2);
        REQUIRE(guest.menu.heard.size() == 2);
        CHECK(guest.menu.heard.back().part == SpeechPart::Stop);
    }
    SECTION("The native end crosses the guest press")
    {
        guest.Press(DialogueAction::Skip);
        ++home.menu.reading.response;
        home.menu.reading.lines = {{ben, {51, 52, 13, "Goodbye"}}};
        Frame();
        CHECK(home.menu.skips == 1);
        CHECK(guest.menu.heard.size() == 1);
        REQUIRE(guest.menu.drawn.size() == 1);
        CHECK(guest.menu.drawn.front().line.topic == 51);
    }
}

TEST_CASE_METHOD(ConversationGames, "The host can join while the guest's native greeting is still opening",
                 "[dialogue][dialogue-race][req:features/dialogue:R1]")
{
    home.menu.onStart = [&](const LineCause&) { home.Ask(); };
    guest.Ask();
    Frame();
    REQUIRE(home.menu.starts.size() == 1);
    CHECK(home.menu.starts.front().player == ben);
    CHECK(home.menu.screen.open);
    CHECK(guest.menu.screen.open);
    CHECK(home.Current() == guest.Current());
}
