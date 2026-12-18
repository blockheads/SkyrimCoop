#pragma once
#include <dialogue/DialoguePort.h>
#include <dialogue/DialogueTypes.h>
#include <dialogue/rules/Intercept.h>
#include <fake/ActorGames.h>
#include <fake/FakeFollowers.h>
#include <fake/FakeHolders.h>
#include <fake/FakePlayback.h>
#include <fake/FakeQuests.h>
#include <fake/FakeScripts.h>
#include <fake/FakeTracking.h>
#include <fake/FixtureGame.h>
#include <functional>
#include <scripts/DirectTypes.h>

namespace Coop::Tests
{
// The conditions on one line, as 29924 reads them. The line's subject is the speaker and its target is the judged
// character, which also fills an empty reference parameter. A guest's copy has a temporary base of its own.
struct FakeConditions
{
    static constexpr uint32_t kPlayerBase = 7;
    struct Item
    {
        uint16_t function{};
        bool onTarget{};
        uint32_t argument{};
        float atLeast{};
    };
    struct Offer
    {
        DialogueLine line;
        std::vector<Item> items;
    };
    std::vector<Offer> offers;
    std::vector<std::pair<PlayerId, ActorLife>> party;
    ActorLife speaker{}, local{}; // local is Skyrim's player on the host's game.
    std::map<SubjectId, uint32_t> bases;
    std::map<std::pair<uint32_t, uint32_t>, float> ranks; // Two bases: GetRelationshipRank 21679.
    std::map<SubjectId, std::set<uint32_t>> factions;

    [[nodiscard]] bool True(const Item& aItem, ActorLife aCharacter) const
    {
        auto subject = speaker, target = aCharacter;
        const auto swap =
            DirectTest::PlayerStandsIn(aItem.function, aCharacter == local, subject == aCharacter, target == aCharacter);
        if (swap.subject)
            subject = local;
        if (swap.target)
            target = local;
        const auto& on = aItem.onTarget ? target : subject;
        float value = 0;
        if (aItem.function == 403)
        {
            const auto rank = ranks.find({bases.at(on.actor), bases.at(target.actor)});
            value = rank == ranks.end() ? 0.f : rank->second;
        }
        else if (aItem.function == 71) // GetInFaction
        {
            const auto held = factions.find(on.actor);
            value = held != factions.end() && held->second.contains(aItem.argument) ? 1.f : 0.f;
        }
        return DirectTest::Passes(value, 3, aItem.atLeast);
    }
    [[nodiscard]] std::vector<LineForPlayer> Judge() const
    {
        std::vector<LineForPlayer> lines;
        for (const auto& offer : offers)
            for (const auto& [player, body] : party)
                if (std::ranges::all_of(offer.items, [&](const Item& aItem) { return True(aItem, body); }))
                    lines.push_back({player, offer.line});
        return lines;
    }
};

struct FakeConversation final : DialoguePort
{
    FakeConditions conditions;
    DialogueReading reading{
        .canSkip = true,
        .greeting = 40,
        .response = 1,
        .lines = {{ana, {10, 11, 12, "Work?"}}, {ben, {10, 13, 12, "Work?"}}, {ben, {20, 21, 22, "Trade"}}}};
    DialogueScreen screen;
    DialogueDisplay display;
    std::vector<LineCause> starts, picks;
    std::vector<NpcSpeech> heard;
    const FakeCopies* speakers{};
    std::vector<DialogueRow> drawn;
    std::vector<DialogueRow> localTopics;
    std::string answer;
    unsigned delay{};
    CursorPosition heldAt;
    bool holding{}, mirror{};
    // The movie takes one click after 750 ms. 52858 starts that interval again.
    void Elapse(unsigned aMs)
    {
        delay = aMs >= delay ? 0 : delay - aMs;
    }
    // 35285 Advance calls BuildList (35287) before ShowList (52857) and VoiceReady (52858).
    void VoiceEnded()
    {
        if (DecideBuild(true, false, mirror, false) == BuildAction::Native && !localTopics.empty())
            drawn = localTopics;
        if (!display.HoldsProgress())
            delay = 750;
    }
    void Hover(float aX, uint32_t aRow)
    {
        screen.cursor = std::pair{aX, 12.f};
        if (heldAt != screen.cursor)
            holding = false;
        if (!holding && aRow < drawn.size())
            screen.highlight = aRow;
    }
    std::function<void(const LineCause&)> onStart, onSay;
    std::function<void()> onSkip;
    PlayerId looking{};
    HeadObservation* head{};
    int closes{}, refills{}, skips{}, ends{}, ready{};
    bool nothing{}, stuck{}, fighting{}, lost{}, opening{true}, accepting{true}, isGuest{}, leaving{};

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
        if (head)
            head->slots[4] = Gaze{aCause.character};
    }
    bool Start(const LineCause& aCause, bool aForced) override
    {
        // 37200 refuses a forced greeting while the manager still has a speaker (35288).
        if (fighting || (aForced && leaving))
            return false;
        starts.push_back(aCause);
        if (onStart)
            onStart(aCause);
        // 37200 can succeed while 35282 has already cleared the manager.
        reading.active = !nothing;
        return true;
    }
    DialogueReading Read(ActorLife) override
    {
        if (fighting || lost)
            return {};
        auto seen = reading;
        if (!conditions.offers.empty())
            seen.lines = conditions.Judge();
        return seen;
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
        if (onSkip)
            onSkip();
    }
    void Release() override
    {
        leaving = false;
    }
    void End() override
    {
        ++ends;
        leaving = true; // shutMenu: the speaker stays until its next update
        looking = {};
        if (head)
            head->slots[4].reset();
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
        mirror = opening && isGuest;
        return opening;
    }
    void Hide() override
    {
        display = {};
        mirror = false;
        // 52663: the training menu hides itself when the dialogue menu closes.
        if (screen.open && std::exchange(screen.training, false))
            screen.otherMenu = false;
        screen.open = false;
        screen.highlight.reset();
        drawn.clear();
        answer.clear();
    }
    bool List(const Conversation& aCurrent, bool aRefill) override
    {
        drawn = aCurrent.rows;
        if (aRefill || !screen.highlight)
        {
            ++refills;
            delay = 750;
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
        answer = aText;
        drawn.clear();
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
        heldAt = screen.cursor;
        holding = true;
    }
    void Hear(const NpcSpeech& aSpeech) override
    {
        if (speakers)
        {
            const auto it = speakers->actors.find(aSpeech.speaker.actor);
            if (it == speakers->actors.end() || it->second.key.body != aSpeech.speaker ||
                !CanHear(aSpeech.part, it->second.process, it->second.key.model != 0))
                return;
        }
        heard.push_back(aSpeech);
    }
};

struct TalkGame
{
    PlayerId id;
    ActorLife player;
    FakeInventory bag;
    FakeFollowers followers;
    FakeCopies copies;
    FakeQuests quests;
    FakeTracking tracking;
    FakePlayback movement{copies};
    FakeConversation menu;
    FakeHolders holders{bag};
    FakeScripts scripts;
    FixtureGame game;
    TalkGame(PlayerId aPlayer, ActorLife aBody, bool aTrade = false)
        : id(aPlayer), player(aBody), game(world, id, ana, player,
                                           {.inventory = bag,
                                            .copies = &copies,
                                            .movement = &movement,
                                            .holders = aTrade ? &holders : nullptr,
                                            .dialogue = &menu,
                                            .scripts = aTrade ? &scripts : nullptr,
                                            .followers = &followers,
                                            .tracking = &tracking,
                                            .quests = &quests})
    {
        menu.speakers = &copies;
        menu.isGuest = id != ana;
    }
    const Conversation& Current()
    {
        return game.Conversations().Current();
    }
    void Ask(ActorLife aNpc = guard, bool aForced = false)
    {
        game.Conversations().Vote({aForced ? DialogueAction::Force : DialogueAction::Talk, player, aNpc, {}, 0, 0, 40});
    }
    bool Click(uint32_t aRow = 0)
    {
        if (!menu.screen.open || menu.screen.otherMenu || menu.delay || aRow >= menu.drawn.size() ||
            aRow >= menu.display.topics.size())
            return false;
        const auto& display = menu.display;
        game.Conversations().Vote(
            {DialogueAction::Pick, player, display.speaker, display.turn, aRow, display.topics[aRow]});
        menu.Answer(menu.drawn[aRow].line.text);
        return true;
    }
    void Press(DialogueAction aAction, uint32_t aRow = 0)
    {
        game.Conversations().Vote(MakeVote(Current(), player, aAction, aRow));
    }
};

struct ConversationGames
{
    TalkGame home{ana, first}, guest{ben, second}, witness{cy, third};
    FixtureGame& host = home.game;
    uint64_t now{1000};

    explicit ConversationGames(bool aTrade = false)
        : home(ana, first, aTrade), guest(ben, second, aTrade), witness(cy, third, aTrade)
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}, {{goldStack, 10}}));
        host.Actors().Report(Dressed(guard));
        guest.game.Actors().Report(Dressed(second));
        Frame();
        static_cast<void>(host.Tools().DrainChat());
        static_cast<void>(guest.game.Tools().DrainChat());
    }
    void JoinThird()
    {
        REQUIRE(host.Join(cy, {third}));
        witness.game.Actors().Report(Dressed(third));
        Frame();
        for (auto* side : {&home, &guest, &witness})
            static_cast<void>(side->game.Tools().DrainChat());
    }
    void Frame(int aCount = 5)
    {
        for (int i = 0; i < aCount; ++i)
        {
            for (auto* side : {&guest, &witness})
                for (auto& packet : side->game.Outgoing())
                    host.Bind(side->id).Receive(std::move(packet.bytes));
            now += 50;
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
            {
                const auto& target = packet.destination == ben ? guest : witness;
                target.game.Bind(ana).Receive(std::move(packet.bytes));
            }
            guest.game.UpdateAt(now);
            witness.game.UpdateAt(now);
            for (auto* side : {&home, &guest, &witness})
                side->game.BetweenFrames();
        }
    }
};
} // namespace Coop::Tests
