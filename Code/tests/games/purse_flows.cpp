// The party's income (inventory-changes.md, "Gold"): gold a player gains every player gains; a spend (training, a
// purchase, a fine) is only its spender's. Each copy carries what its owner does.
#include "Party.h"
#include "Fixtures.h"
#include <Messages/NotifyChatMessageBroadcast.h>

namespace
{
constexpr uint32_t kGold = 0x0000000F;

// Each game's own player carries its gold, and every copy of a player there carries what that player's game does.
bool Carry(Party& aParty, std::initializer_list<std::pair<World*, int32_t>> aGames)
{
    for (const auto& [pGame, cGold] : aGames)
        if (Party::Engine(*pGame).CountOf(FakeEngine::kPlayer, kGold) != cGold)
            return false;
    for (const auto& [pGame, cGold] : aGames)
    {
        const FakeEngine& cEngine = Party::Engine(*pGame);
        for (const uint32_t cCopy : PlayerCopies(cEngine))
        {
            const int32_t cCarried = cEngine.CountOf(cCopy, kGold);
            if (std::ranges::none_of(aGames, [&](const auto& acOther) { return acOther.first != pGame && acOther.second == cCarried; }))
                return false;
        }
    }
    return true;
}

// The chat lines this game is told.
struct Told
{
    explicit Told(World& aGame)
        : ChatSink(aGame.GetDispatcher().sink<NotifyChatMessageBroadcast>().connect<&Told::OnChat>(*this))
    {
    }
    void OnChat(const NotifyChatMessageBroadcast& acLine) { Chat.push_back(acLine.ChatMessage); }
    // A line naming the spender: "<name> <spend word> <gold> gold".
    [[nodiscard]] bool HeardSpent(const std::string& acSpender, int32_t aGold) const
    {
        return std::ranges::any_of(Chat, [&](const std::string& acLine) {
            return acLine.starts_with(acSpender + " ") && acLine.ends_with(std::format(" {} gold", aGold));
        });
    }
    std::vector<std::string> Chat;
    entt::scoped_connection ChatSink;
};

std::string Golds(std::initializer_list<World*> aGames)
{
    std::string text;
    for (World* pGame : aGames)
    {
        const FakeEngine& cEngine = Party::Engine(*pGame);
        text += std::format("[player {}", cEngine.CountOf(FakeEngine::kPlayer, kGold));
        for (const uint32_t cCopy : PlayerCopies(cEngine))
            text += std::format(", copy {}", cEngine.CountOf(cCopy, kGold));
        text += "] ";
    }
    return text;
}
} // namespace

SCENARIO("Income is every player's, a spend only its spender's", "[purse]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; },
                "each game has the other's player");
    const auto cCarry = [&](int32_t aHost, int32_t aGuest, const std::string& acStep) {
        party.Until([&] { return Carry(party, {{&party.Host(), aHost}, {&party.Guest(), aGuest}}); }, acStep,
                    [&] { return Golds({&party.Host(), &party.Guest()}); });
    };

    party.As(party.Guest(), [&] { guest.GetsItem(FakeEngine::kPlayer, kGold, 100); });
    cCarry(100, 100, "the guest's loot is every player's: both carry 100");

    WHEN("the host's player spends some")
    {
        party.As(party.Host(), [&] { host.LosesItem(FakeEngine::kPlayer, kGold, 40); });
        cCarry(60, 100, "only the host's player paid");
        party.Agree("the games agree on the gold");
    }

    WHEN("the guest's player spends some (training)")
    {
        party.As(party.Guest(), [&] { guest.LosesItem(FakeEngine::kPlayer, kGold, 30); });
        cCarry(100, 70, "only the guest's player paid");
        party.As(party.Host(), [&] { host.GetsItem(FakeEngine::kPlayer, kGold, 5); });
        cCarry(105, 75, "the host's income still reaches the guest");
    }

    WHEN("the host's script pays the guest's copy (a quest reward the guest's action ran, rule 2)")
    {
        party.As(party.Host(), [&] { host.GetsItem(PlayerCopies(host)[0], kGold, 25); });
        cCarry(125, 125, "the reward is every player's");
    }

    WHEN("the host's script takes gold from the guest's copy")
    {
        party.As(party.Host(), [&] { host.LosesItem(PlayerCopies(host)[0], kGold, 10); });
        cCarry(100, 90, "only the guest's player paid");
    }

    WHEN("a player spends more than it has")
    {
        party.As(party.Guest(), [&] { guest.LosesItem(FakeEngine::kPlayer, kGold, 100); });
        party.As(party.Host(), [&] { host.LosesItem(PlayerCopies(host)[0], kGold, 50); });
        cCarry(100, 0, "its gold is empty, not below, and the other's is untouched");
    }
}

SCENARIO("A guest joining keeps its own gold, then shares income", "[purse]")
{
    Party party(2, SmokeWorld, false);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& first = Party::Engine(party.Guest(0));
    party.As(party.Host(), [&] { host.GetsItem(FakeEngine::kPlayer, kGold, 300); });
    party.As(party.Guest(0), [&] { first.GetsItem(FakeEngine::kPlayer, kGold, 999); });

    party.Join(party.Guest(0));
    party.Until([&] { return PlayerCopies(host).size() == 1 && Carry(party, {{&party.Host(), 300}, {&party.Guest(0), 999}}); },
                "the joining guest and its copy keep its 999", [&] { return Golds({&party.Host(), &party.Guest(0)}); });

    party.As(party.Guest(0), [&] { first.GetsItem(FakeEngine::kPlayer, kGold, 50); });
    party.Until([&] { return Carry(party, {{&party.Host(), 350}, {&party.Guest(0), 1049}}); }, "both gain the 50",
                [&] { return Golds({&party.Host(), &party.Guest(0)}); });

    constexpr int32_t cSecond = 77;
    party.As(party.Guest(1), [&] { Party::Engine(party.Guest(1)).GetsItem(FakeEngine::kPlayer, kGold, cSecond); });
    party.Join(party.Guest(1));
    party.Until([&] { return PlayerCopies(Party::Engine(party.Guest(1))).size() == 2 &&
                             Carry(party, {{&party.Host(), 350}, {&party.Guest(0), 1049}, {&party.Guest(1), cSecond}}); },
                "the second guest keeps its own; every copy carries its owner's",
                [&] { return Golds({&party.Host(), &party.Guest(0), &party.Guest(1)}); });
    party.Agree("every copy carries what its owner does");
}

// A spend is only its spender's, but every game's chat names who spent it.
SCENARIO("The host's spending is told in every game's chat", "[purse]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    const auto cGames = {&party.Host(), &party.Guest()};
    party.Until([&] { return PlayerCopies(host).size() == 1; }, "the host has the guest's player");
    party.As(party.Host(), [&] { host.GetsItem(FakeEngine::kPlayer, kGold, 100); });
    party.Until([&] { return Carry(party, {{&party.Host(), 100}, {&party.Guest(), 100}}); }, "every player carries 100",
                [&] { return Golds(cGames); });

    Told hostTold(party.Host()), guestTold(party.Guest());

    party.As(party.Host(), [&] { host.LosesItem(FakeEngine::kPlayer, kGold, 30); });
    party.Until([&] { return Carry(party, {{&party.Host(), 70}, {&party.Guest(), 100}}); }, "only the host's player paid",
                [&] { return Golds(cGames); });
    THEN("every game's chat tells the host's player spent 30 gold")
        party.Until([&] { return hostTold.HeardSpent(host.Name, 30) && guestTold.HeardSpent(host.Name, 30); }, "every game's chat tells it");
}
