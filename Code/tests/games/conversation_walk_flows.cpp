#include <algorithm>
#include <cstdlib>
#include <fake/ConversationGames.h>
#include <fake/FixtureGame.h>
#include <random>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint32_t story = 0x36191;
const DialogueLine ask{0x3001, 0x4001, story};
const DialogueLine more{0x3002, 0x4002, story};
const DialogueLine back{0x3003, 0x4003, story};
const DialogueLine bye{0x3004, 0x4004, story};

unsigned Setting(const char* aName, unsigned aDefault)
{
    const auto* value = std::getenv(aName);
    return value ? static_cast<unsigned>(std::strtoul(value, nullptr, 10)) : aDefault;
}

// The real Game hosts a three-deep topic tree. The fixture supplies Skyrim's next list,
// its voice files and the fragment that runs on More. Check the results on every game.
struct Walk
{
    TalkGame home{ana, first};
    FixtureGame& host = home.game;
    ActorLife npc{guard};
    std::map<PlayerId, std::unique_ptr<TalkGame>> guests;
    uint32_t number{}, spoken{}, last{};
    std::map<PlayerId, std::vector<std::string>> expected;
    std::mt19937 random;

    explicit Walk(unsigned aSeed) : random(aSeed)
    {
        home.quests.records[story] = {story, kQuestRunning};
        REQUIRE(host.Join(ana, {first}));
        host.Actors().Report(Dressed(npc));
        Connect();
        if (!(aSeed % 2))
            Connect();
        home.menu.onStart = [&](const LineCause&) {
            Choices(0);
            Voice();
        };
        home.menu.onSay = [&](const LineCause& aLine) {
            last = aLine.topic;
            Voice();
            if (last == more.topic)
            {
                auto& quest = home.quests.records.at(story);
                quest.stage += 10;
                quest.done.push_back(quest.stage);
                host.JournalInput()->Changed(story);
            }
        };
        Frame(10);
        home.Ask(npc);
        Frame(6);
        home.Press(DialogueAction::Pick, 1);
        Check();
    }

    void Voice()
    {
        const auto file = "Data\\Sound\\Voice\\Skyrim.esm\\Guard\\" + std::to_string(++spoken) + ".fuz";
        for (const auto& [id, side] : guests)
            expected[id].push_back(file);
        host.Spoken({npc, SpeechPart::Voice, file});
    }

    void Choices(uint32_t aAfter)
    {
        auto& reading = home.menu.reading;
        reading.lines.clear();
        reading.goodbye = false;
        last = 0;
        const auto add = [&](DialogueLine aLine, std::string aText) {
            aLine.text = std::move(aText);
            reading.lines.push_back({ana, aLine});
            for (const auto& [id, side] : guests)
                reading.lines.push_back({id, aLine});
        };
        if (aAfter != ask.topic)
            add(ask, "Ask");
        if (aAfter != more.topic)
            add(more, "More");
        if (aAfter == ask.topic || aAfter == more.topic)
            add(back, "Back");
        add(bye, "Goodbye");
    }

    void Connect()
    {
        ++number;
        const PlayerId id{100 + number};
        const ActorLife body{SubjectId{0x500000000ULL + number}, LifeId{1}};
        auto side = std::make_unique<TalkGame>(id, body);
        side->quests.records[story] = {story, kQuestRunning};
        REQUIRE(host.Join(id, {body}));
        side->game.Actors().Report(Dressed(body));
        guests.emplace(id, std::move(side));
    }

    void Frame(int aCount)
    {
        for (int i = 0; i < aCount; ++i)
        {
            for (auto& [id, side] : guests)
                for (auto& packet : side->game.Outgoing())
                    host.Bind(id).Receive(std::move(packet.bytes));
            host.UpdateAt(0);
            for (auto& packet : host.Outgoing())
                guests.at(packet.destination)->game.Bind(ana).Receive(std::move(packet.bytes));
            host.BetweenFrames();
            for (auto& [id, side] : guests)
            {
                side->game.UpdateAt(0);
                side->game.BetweenFrames();
                side->copies.Render();
            }
            home.copies.Render();
        }
    }

    void Check()
    {
        Frame(9);
        const auto& state = home.Current();
        const auto& quest = home.quests.records.at(story);
        CHECK(quest.stage == 10 * std::ranges::count(home.menu.picks, more.topic, &LineCause::topic));
        const auto menu = [&](TalkGame& aSide) {
            REQUIRE(aSide.Current() == state);
            const bool in = std::ranges::find(state.participants, aSide.id) != state.participants.end();
            REQUIRE(aSide.menu.screen.open == in);
            if (!in)
                return;
            REQUIRE(aSide.menu.display.speaker == npc);
            REQUIRE(aSide.menu.display.turn == state.turn);
            REQUIRE(aSide.menu.drawn == state.rows);
            REQUIRE(aSide.menu.answer == state.picked);
            if (!state.rows.empty())
                CHECK(aSide.menu.screen.highlight == state.highlight);
        };
        menu(home);
        for (auto& [id, side] : guests)
        {
            menu(*side);
            CHECK(side->quests.records.at(story) == quest);
            CHECK(side->menu.picks.empty());
            std::vector<std::string> voices;
            for (const auto& part : side->menu.heard)
                if (part.part == SpeechPart::Voice)
                    voices.push_back(part.text);
            REQUIRE(voices == expected[id]);
        }
    }

    void Step()
    {
        const auto index = std::uniform_int_distribution<size_t>(0, guests.size())(random);
        auto& side = index ? *std::next(guests.begin(), static_cast<ptrdiff_t>(index - 1))->second : home;
        const auto action = std::uniform_int_distribution<int>(0, 99)(random);
        CAPTURE(side.id, action);
        if (action < 25)
            side.Ask(npc);
        else if (action < 37)
            side.Press(DialogueAction::Leave);
        else if (action < 62)
            side.Press(DialogueAction::Pick, static_cast<uint32_t>(random() % 3));
        else if (action < 70)
            side.Press(DialogueAction::Skip);
        else if (action < 78)
            side.Press(DialogueAction::Highlight, static_cast<uint32_t>(random() % 3));
        else if (action < 92)
        {
            if (last == bye.topic)
                home.menu.reading.active = false;
            else if (last)
                Choices(last);
        }
        else if (action < 96)
        {
            if (action == 92)
                host.Actors().RetireNpc(npc);
            else if (action == 93)
                home.menu.fighting = true;
            else
            {
                auto dead = Dressed(npc);
                dead.state.dead = true;
                host.Actors().Report(dead);
            }
            Check();
            REQUIRE_FALSE(home.menu.reading.active);
            home.menu.fighting = false;
            npc.actor = SubjectId{static_cast<uint64_t>(npc.actor) + 1};
            host.Actors().Report(Dressed(npc));
            Frame(9);
        }
        else if (index)
        {
            const auto id = side.id;
            Check();
            host.Leave(id);
            guests.erase(id);
            Frame(4);
            Connect();
            Frame(9);
        }
        Frame(static_cast<int>(random() % 3));
    }
};
} // namespace

TEST_CASE("A seeded dialogue walk agrees on every list, voice and quest fragment",
          "[dialogue][dialogue-walk][req:features/dialogue:R5][req:general/once:R1]")
{
    const auto from = Setting("DIALOGUE_WALK_FROM", 1);
    const auto count = Setting("DIALOGUE_WALK_SEEDS", 6);
    const auto steps = Setting("DIALOGUE_WALK_STEPS", 80);
    for (unsigned i = 0; i < count; ++i)
    {
        const auto seed = from + i;
        CAPTURE(seed);
        Walk walk(seed);
        for (unsigned step = 0; step < steps; ++step)
        {
            CAPTURE(step);
            walk.Step();
            if (step % 10 == 9)
                walk.Check();
        }
        walk.Check();
        walk.home.Press(DialogueAction::Leave);
        for (auto& [id, side] : walk.guests)
            side->Press(DialogueAction::Leave);
        walk.Check();
        CHECK(walk.home.Current() == Conversation{});
        CHECK_FALSE(walk.home.menu.reading.active);
    }
}

TEST_CASE_METHOD(ConversationGames, "Two guests and a repeated ask share one greeting until the last Tab",
                 "[dialogue][dialogue-walk][req:features/dialogue:R1][req:features/dialogue:R5]")
{
    JoinThird();
    guest.Ask();
    guest.Ask();
    witness.Ask();
    Frame();
    CHECK(home.menu.starts.size() == 1);
    CHECK_FALSE(home.menu.screen.open);
    REQUIRE(guest.menu.screen.open);
    CHECK(witness.menu.drawn == guest.menu.drawn);
    CHECK(guest.Current().participants.size() == 2);
    guest.Press(DialogueAction::Leave);
    Frame();
    CHECK(witness.menu.screen.open);
    CHECK(home.menu.ends == 0);
    witness.Press(DialogueAction::Leave);
    Frame();
    CHECK(home.menu.ends == 1);
    CHECK(guest.Current() == Conversation{});
    CHECK_FALSE(witness.menu.screen.open);
}

TEST_CASE_METHOD(ConversationGames, "A refused second NPC is forgotten and can be asked again after Tab",
                 "[dialogue][dialogue-walk][req:features/dialogue:R2]")
{
    const ActorLife other{SubjectId{0x1012345680}, LifeId{6}};
    host.Actors().Report(Dressed(other));
    Frame();
    home.Ask();
    guest.Ask(other);
    Frame();
    CHECK(home.Current().speaker == guard);
    CHECK_FALSE(guest.menu.screen.open);
    const auto refusal = guest.game.Tools().DrainChat();
    REQUIRE(refusal.size() == 1);
    CHECK(refusal.front().text == "You can't start another conversation right now.");
    home.Press(DialogueAction::Leave);
    Frame();
    CHECK(home.Current() == Conversation{});
    CHECK(home.menu.starts.size() == 1);
    guest.Ask(other);
    Frame();
    CHECK(guest.menu.display.speaker == other);
    CHECK(home.menu.starts.size() == 2);
}

TEST_CASE_METHOD(ConversationGames, "An ask crossing the last Tab belongs to the surviving conversation",
                 "[dialogue][dialogue-walk][req:features/dialogue:R1]")
{
    home.Ask();
    Frame();
    const auto firstTalk = home.Current().turn.conversation;
    guest.Ask();
    SECTION("The guest's ask arrived first")
    {
        for (auto& packet : guest.game.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        home.Press(DialogueAction::Leave);
        Frame();
        CHECK(guest.Current().turn.conversation == firstTalk);
        CHECK(home.menu.starts.size() == 1);
    }
    SECTION("The host's Tab arrived first")
    {
        home.Press(DialogueAction::Leave);
        Frame();
        CHECK(guest.Current().turn.conversation != firstTalk);
        CHECK(home.menu.starts.size() == 2);
    }
    CHECK_FALSE(home.menu.screen.open);
    CHECK(guest.menu.screen.open);
    CHECK(guest.menu.drawn == home.Current().rows);
    CHECK(home.Current().participants == std::vector{ben});
}

TEST_CASE_METHOD(ConversationGames, "A greeting survives native line end on a game with no open movie",
                 "[dialogue][dialogue-race][req:features/dialogue:R1]")
{
    guest.Ask();
    Frame();
    const auto list = guest.menu.drawn;
    REQUIRE(list.size() == 2);
    ++home.menu.reading.response;
    ++home.menu.reading.build;
    Frame();
    CHECK_FALSE(home.menu.screen.open);
    CHECK(guest.menu.drawn == list);
    guest.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().info == 13);
}

TEST_CASE_METHOD(ConversationGames, "An end script holds the guest's goodbye even when the host asks to join",
                 "[dialogue][dialogue-race][req:features/dialogue:R5]")
{
    home.menu.reading.lines = {{ben, {31, 32, 33, "Follow me"}}};
    home.menu.onSay = [&](const LineCause&) { home.menu.reading.goodbye = true; };
    guest.Ask();
    Frame();
    guest.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(guest.Current().goodbye);
    home.Ask();
    Frame();
    CHECK_FALSE(home.menu.screen.open);
    CHECK(home.menu.reading.active);
    CHECK(guest.menu.screen.open);
    CHECK(guest.menu.answer == "Follow me");
    CHECK(home.menu.starts.size() == 1);
    CHECK(home.menu.ends == 0);
    home.menu.reading.active = false;
    Frame();
    CHECK(home.menu.ends == 1);
    CHECK_FALSE(guest.menu.screen.open);
}

TEST_CASE_METHOD(ConversationGames, "The courier delivers two invisible responses without soliciting a choice",
                 "[dialogue][force-greet][req:features/dialogue:R5][req:features/dialogue:E11]")
{
    home.menu.reading.continued = true;
    home.Ask(guard, true);
    Frame();
    for (const auto* line : {"A letter for you.", "I've got to go."})
    {
        host.Spoken({guard, SpeechPart::Subtitle, line});
        ++home.menu.reading.response;
        Frame();
        CHECK(home.menu.screen.open);
        CHECK(guest.menu.screen.open);
        CHECK(home.menu.drawn.empty());
        CHECK(guest.menu.drawn.empty());
        REQUIRE_FALSE(guest.menu.heard.empty());
        CHECK(guest.menu.heard.back().text == line);
        guest.Press(DialogueAction::Pick);
        Frame();
        CHECK(home.menu.picks.empty());
    }
    home.menu.reading.active = false;
    Frame();
    CHECK_FALSE(home.menu.screen.open);
    CHECK_FALSE(guest.menu.screen.open);
}

TEST_CASE_METHOD(ConversationGames, "Starting HousePurchase in play opens its guest dialogue before a pick",
                 "[dialogue][quests][req:features/dialogue:R3]")
{
    constexpr uint32_t house = 0xA7B33;
    home.quests.records[house] = {house};
    guest.quests.records[house] = {house};
    guest.Ask();
    Frame();
    CHECK(guest.quests.dialogue.empty());
    home.quests.records[house].flags = kQuestRunning;
    host.JournalInput()->Changed(house);
    home.menu.reading.lines.push_back({ben, {0xA7B19, 0xA7B31, house, "Buy a house"}});
    Frame(10);
    CHECK(guest.quests.records.at(house).flags == kQuestRunning);
    CHECK(guest.quests.dialogue == std::vector{house});
    REQUIRE(guest.menu.drawn.size() == 3);
    CHECK(guest.menu.drawn.back().line.quest == house);
    guest.Press(DialogueAction::Pick, 2);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().info == 0xA7B31);
}
