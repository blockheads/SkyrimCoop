#pragma once
#include <dialogue/DialoguePort.h>
#include <fake/ActorGames.h>
#include <functional>

namespace Coop::Tests
{
struct FakeConversation final : DialoguePort
{
    DialogueReading reading{
        .canSkip = true,
        .greeting = 40,
        .response = 1,
        .lines = {{ana, {10, 11, 12, "Work?"}}, {ben, {10, 13, 12, "Work?"}}, {ben, {20, 21, 22, "Trade"}}}};
    DialogueScreen screen;
    DialogueDisplay display;
    std::vector<LineCause> starts, picks;
    std::vector<NpcSpeech> heard;
    std::vector<DialogueRow> drawn;
    std::string answer;
    std::function<void(const LineCause&)> onSay;
    PlayerId looking{};
    int closes{}, refills{}, skips{}, ends{}, ready{};
    bool nothing{}, stuck{}, fighting{}, lost{}, opening{true}, accepting{true};

    int64_t gold{};
    void PartyGold(int64_t aGold) override
    {
        gold = aGold;
    }
    bool Bind(const CopyView&, std::span<const ActorSource>, ActorLife) override
    {
        return accepting;
    }
    void Reset(bool aReplaced) override
    {
        if (!aReplaced)
            Hide();
    }
    std::optional<float> Distance(ActorLife, ActorLife aBody) override
    {
        return aBody == second ? 5.f : 100.f;
    }
    void Face(const LineCause& aCause) override
    {
        looking = aCause.player;
    }
    bool Start(const LineCause& aCause, bool) override
    {
        starts.push_back(aCause);
        // 37200 can succeed while 35282 has already cleared the manager.
        reading.active = !nothing;
        return true;
    }
    DialogueReading Read(ActorLife) override
    {
        return fighting || lost ? DialogueReading{} : reading;
    }
    bool Say(const LineCause& aCause) override
    {
        picks.push_back(aCause);
        if (onSay)
            onSay(aCause);
        ++reading.response;
        reading.lines.clear();
        return true;
    }
    void Skip() override
    {
        ++skips;
        ++reading.response;
    }
    void End() override
    {
        ++ends;
        reading.active = false;
    }
    DialogueScreen Screen() override
    {
        return screen;
    }
    void CloseWindows() override
    {
        ++closes;
        screen.otherMenu = stuck;
    }
    bool Open(const Conversation&) override
    {
        screen.open = screen.ready = opening;
        return opening;
    }
    void Hide() override
    {
        display = {};
        screen.open = false;
        screen.highlight.reset();
        drawn.clear();
        answer.clear();
    }
    bool List(const Conversation& aCurrent, bool aRefill) override
    {
        drawn = aCurrent.rows;
        if (aRefill)
        {
            ++refills;
            screen.highlight = 0;
        }
        answer.clear();
        return true;
    }
    void Listen() override
    {
        ++ready;
    }
    bool Answer(std::string_view aText) override
    {
        drawn.clear();
        answer = aText;
        screen.highlight.reset();
        return true;
    }
    void Display(const DialogueDisplay& aDisplay) override
    {
        display = aDisplay;
    }
    void Highlight(uint32_t aRow) override
    {
        screen.highlight = aRow;
    }
    void Hear(const NpcSpeech& aSpeech) override
    {
        heard.push_back(aSpeech);
    }
};

struct TalkGame
{
    PlayerId id;
    ActorLife player;
    FakeInventory bag;
    FakeConversation menu;
    Game game;
    TalkGame(PlayerId aPlayer, ActorLife aBody)
        : id(aPlayer), player(aBody), game(world, id, ana, player, {.inventory = bag, .dialogue = &menu})
    {
    }
    const Conversation& Current()
    {
        return game.Conversations().Current();
    }
    void Ask(ActorLife aNpc = guard, bool aForced = false)
    {
        game.Conversations().Vote({aForced ? DialogueAction::Force : DialogueAction::Talk, player, aNpc, {}, 0, 0, 40});
    }
    void Press(DialogueAction aAction, uint32_t aRow = 0)
    {
        game.Conversations().Vote(MakeVote(Current(), player, aAction, aRow));
    }
};

struct ConversationGames
{
    TalkGame home{ana, first}, guest{ben, second}, witness{cy, third};
    Game& host = home.game;

    ConversationGames()
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}, {{goldStack, 10}}));
        host.Actors().Report(Dressed(guard));
        guest.game.Actors().Report(Dressed(second));
        Frame();
        static_cast<void>(host.Tools().DrainChat());
        static_cast<void>(guest.game.Tools().DrainChat());
    }
    void Frame(int aCount = 5)
    {
        for (int i = 0; i < aCount; ++i)
        {
            for (auto* side : {&guest, &witness})
                for (auto& packet : side->game.Outgoing())
                    host.Bind(side->id).Receive(std::move(packet.bytes));
            host.Update();
            for (auto& packet : host.Outgoing())
            {
                const auto& target = packet.destination == ben ? guest : witness;
                target.game.Bind(ana).Receive(std::move(packet.bytes));
            }
            guest.game.Update();
            witness.game.Update();
            for (auto* side : {&home, &guest, &witness})
                side->game.BetweenFrames();
        }
    }
};
} // namespace Coop::Tests
