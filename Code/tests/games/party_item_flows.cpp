// Party items (inventory-changes.md, "Party items"): a stack a quest alias holds is the party's, every player carrying a
// mirror named "[Q] <name>"; a key or the story's gift is copied, every player getting its own plain one. Ordinary loot
// stays the finder's own.
#include "Party.h"
#include "Fixtures.h"

#include <items/Overrides.h>
#include <items/ContainerTransfers.h>

namespace
{
constexpr uint32_t kSword = 0x00012EB7; // Iron Sword
constexpr const char* kTagged = "[Q] Iron Sword";

// Every game's engine names the sword, as the game's data does.
void NameSword(Party& aParty)
{
    for (World* pGame : {&aParty.Host(), &aParty.Guest()})
        Party::Engine(*pGame).FormNames[kSword] = "Iron Sword";
}

// The party's copies the actor carries: its stacks of the sword named with the tag.
int32_t PartyCopies(const FakeEngine& acEngine, uint32_t aActor)
{
    int32_t count = 0;
    for (const auto& cEntry : acEngine.EntriesOf(aActor, kSword))
        if (cEntry.ExtraName == kTagged)
            count += cEntry.Count;
    return count;
}

// Every game's player and every player copy carries aCount of the party's swords.
bool AllCarry(std::initializer_list<World*> aGames, int32_t aCount)
{
    for (World* pGame : aGames)
    {
        const FakeEngine& cEngine = Party::Engine(*pGame);
        if (PartyCopies(cEngine, FakeEngine::kPlayer) != aCount)
            return false;
        for (const uint32_t cCopy : PlayerCopies(cEngine))
            if (PartyCopies(cEngine, cCopy) != aCount)
                return false;
    }
    return true;
}

std::string Swords(std::initializer_list<World*> aGames)
{
    std::string text;
    for (World* pGame : aGames)
    {
        const FakeEngine& cEngine = Party::Engine(*pGame);
        text += std::format("[player {} of {}", PartyCopies(cEngine, FakeEngine::kPlayer), cEngine.CountOf(FakeEngine::kPlayer, kSword));
        for (const uint32_t cCopy : PlayerCopies(cEngine))
            text += std::format(", copy {} of {}", PartyCopies(cEngine, cCopy), cEngine.CountOf(cCopy, kSword));
        text += "] ";
    }
    return text;
}
} // namespace

// Every game's player and every player copy carries aCount plain swords, none tagged.
bool AllCarryPlain(std::initializer_list<World*> aGames, int32_t aCount)
{
    for (World* pGame : aGames)
    {
        const FakeEngine& cEngine = Party::Engine(*pGame);
        std::vector<uint32_t> holders = PlayerCopies(cEngine);
        holders.push_back(FakeEngine::kPlayer);
        for (const uint32_t cHolder : holders)
            if (cEngine.CountOf(cHolder, kSword) != aCount || PartyCopies(cEngine, cHolder) != 0)
                return false;
    }
    return true;
}

SCENARIO("A quest's reward is copied: every player gets its own, plain", "[party-items]")
{
    Party party(1, SmokeWorld);
    NameSword(party);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    const auto cGames = {&party.Host(), &party.Guest()};
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; },
                "each game has the other's player");

    party.As(party.Host(), [&] { host.QuestGivesItem(FakeEngine::kPlayer, kSword, 1); });
    party.Until([&] { return AllCarryPlain(cGames, 1); }, "every player and copy carries one plain sword", [&] { return Swords(cGames); });

    WHEN("the guest drops its own")
    {
        party.As(party.Guest(), [&] { guest.Drops(FakeEngine::kPlayer, kSword, 1); });
        party.Until([&] { return guest.CountOf(FakeEngine::kPlayer, kSword) == 0 && host.CountOf(PlayerCopies(host)[0], kSword) == 0; },
                    "the guest and its copy carry none", [&] { return Swords(cGames); });
        THEN("the host's player keeps its own")
        {
            CHECK(host.CountOf(FakeEngine::kPlayer, kSword) == 1);
            CHECK(guest.CountOf(PlayerCopies(guest)[0], kSword) == 1);
        }
    }
}

SCENARIO("A quest's reward on a guest's character is copied to every player, once", "[party-items]")
{
    Party party(1, SmokeWorld);
    NameSword(party);
    FakeEngine& host = Party::Engine(party.Host());
    const auto cGames = {&party.Host(), &party.Guest()};
    party.Until([&] { return PlayerCopies(host).size() == 1; }, "the host has the guest's player");
    party.As(party.Host(), [&] { host.QuestGivesItem(PlayerCopies(host)[0], kSword, 1); }); // rule 2: the guest's copy
    party.Until([&] { return AllCarryPlain(cGames, 1); }, "every player carries one", [&] { return Swords(cGames); });
    const auto cUntil = GameClock::Now() + std::chrono::milliseconds(300);
    party.Until([&] { return GameClock::Now() > cUntil; }, "a while passes");
    CHECK(AllCarryPlain(cGames, 1));
    INFO(Swords(cGames));
}

namespace
{
constexpr uint32_t kKey = 0x00093B08; // Key to Breezehome

void NameKey(FakeEngine& aEngine)
{
    aEngine.FormNames[kKey] = "Key to Breezehome";
    aEngine.ItemForms[kKey].Type = 45; // KEYM
}

// Every game's player and copy carries exactly one plain key.
bool OneKeyEach(const FakeEngine& acHost, const FakeEngine& acGuest)
{
    for (const FakeEngine* pEngine : {&acHost, &acGuest})
    {
        std::vector<uint32_t> holders = PlayerCopies(*pEngine);
        holders.push_back(FakeEngine::kPlayer);
        for (const uint32_t cHolder : holders)
        {
            const auto cStacks = pEngine->EntriesOf(cHolder, kKey);
            if (pEngine->CountOf(cHolder, kKey) != 1 || cStacks.size() != 1 || !cStacks[0].ExtraName.empty())
                return false;
        }
    }
    return true;
}

std::string Keys(const FakeEngine& acHost, const FakeEngine& acGuest)
{
    return std::format("host {}, host's copy {}, guest {}, guest's copy {}", acHost.CountOf(FakeEngine::kPlayer, kKey),
                       acHost.CountOf(PlayerCopies(acHost)[0], kKey), acGuest.CountOf(FakeEngine::kPlayer, kKey),
                       acGuest.CountOf(PlayerCopies(acGuest)[0], kKey));
}
} // namespace

SCENARIO("A guest finds a key: every player gets one, the guest's own never taken back", "[party-items]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    NameKey(host);
    NameKey(guest);
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; }, "each game has the other's player");
    party.As(party.Guest(), [&] { guest.GetsItem(FakeEngine::kPlayer, kKey, 1); });
    bool left = false;
    party.Until(
        [&] {
            left = left || guest.CountOf(FakeEngine::kPlayer, kKey) == 0;
            return OneKeyEach(host, guest);
        },
        "every player and copy carries one plain key", [&] { return Keys(host, guest); });
    CHECK_FALSE(left);

    WHEN("the guest drops its key and picks it up again")
    {
        uint32_t loose = 0;
        party.As(party.Guest(), [&] { loose = guest.DropsInWorld(guest.EntriesOf(FakeEngine::kPlayer, kKey).at(0)); });
        party.Until([&] { return guest.CountOf(FakeEngine::kPlayer, kKey) == 0 && guest.Loose.contains(loose); }, "the guest's key lies on the ground");
        CHECK(host.CountOf(FakeEngine::kPlayer, kKey) == 1); // the host's player keeps its own
        party.As(party.Guest(), [&] { guest.PicksUp(loose); });
        party.Until([&] { return guest.CountOf(FakeEngine::kPlayer, kKey) == 1; }, "the guest carries it again", [&] { return Keys(host, guest); });
        const auto cUntil = GameClock::Now() + std::chrono::milliseconds(300);
        party.Until([&] { return GameClock::Now() > cUntil; }, "a while passes");
        INFO(Keys(host, guest));
        CHECK(OneKeyEach(host, guest)); // nobody got a second
    }
}

SCENARIO("The host's player finds a key a guest already carries: nobody gets a second", "[party-items]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    NameKey(host);
    NameKey(guest);
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; }, "each game has the other's player");
    party.As(party.Guest(), [&] { guest.GetsItem(FakeEngine::kPlayer, kKey, 1); });
    party.Until([&] { return OneKeyEach(host, guest); }, "every player carries one key", [&] { return Keys(host, guest); });
    party.As(party.Host(), [&] { host.GetsItem(FakeEngine::kPlayer, kKey, 1); }); // a second, looted
    party.Until([&] { return host.CountOf(FakeEngine::kPlayer, kKey) == 2; }, "the host's player carries two");
    const auto cUntil = GameClock::Now() + std::chrono::milliseconds(300);
    party.Until([&] { return GameClock::Now() > cUntil; }, "a while passes");
    CHECK(guest.CountOf(FakeEngine::kPlayer, kKey) == 1);
}

SCENARIO("Ordinary loot stays the finder's own", "[party-items]")
{
    Party party(1, SmokeWorld);
    NameSword(party);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopies(host).size() == 1; }, "the host has the guest's player");
    party.As(party.Guest(), [&] { guest.GetsItem(FakeEngine::kPlayer, kSword, 1); });
    party.Until([&] { return host.CountOf(PlayerCopies(host)[0], kSword) == 1; }, "the host's copy of the guest carries it");
    THEN("the host's player does not, and nobody's is tagged")
    {
        CHECK(host.CountOf(FakeEngine::kPlayer, kSword) == 0);
        CHECK(PartyCopies(guest, FakeEngine::kPlayer) == 0);
    }
}

SCENARIO("A guest joining carries the party's quest items, not stale ones it brought, nor earlier gifts", "[party-items]")
{
    static constexpr uint32_t kClaw = 0x00039647; // the Golden Claw, MS13's GoldenClaw alias holding it
    Party party(1, [](FakeEngine& aEngine) {
        SmokeWorld(aEngine);
        aEngine.FormNames[kClaw] = "Golden Claw";
    }, false);
    NameSword(party);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Host(), [&] {
        host.AliasCreatesIn(FakeEngine::kPlayer, kClaw, {0x39645, 30, true});
        host.QuestGivesItem(FakeEngine::kPlayer, kSword, 1); // before the guest joins: the host's only
    });
    // The guest's record carries a quest item mirror from an earlier session that the party no longer has.
    Inventory::Entry stale;
    stale.BaseId = GameId{0, 0x00093B08};
    stale.Count = 1;
    stale.ExtraName = "[Q] Key to Breezehome";
    party.As(party.Guest(), [&] { ScopedInventoryOverride _; guest.GetsItem(FakeEngine::kPlayer, stale); });

    party.Join(party.Guest());
    const auto cMirror = [](const FakeEngine& acEngine, uint32_t aHolder) {
        const auto cEntries = acEngine.EntriesOf(aHolder, kClaw);
        return cEntries.size() == 1 && cEntries[0].ExtraName == "[Q] Golden Claw";
    };
    party.Until([&] { return PlayerCopies(host).size() == 1 && cMirror(guest, FakeEngine::kPlayer) && cMirror(host, PlayerCopies(host)[0]); },
                "the joining guest and its copy carry the party's claw", [&] {
                    std::string text;
                    for (const auto& [cName, cEngine, cHolder] : {std::tuple{"guest", &guest, FakeEngine::kPlayer}, std::tuple{"host", &host, FakeEngine::kPlayer}})
                        for (const auto& cEntry : cEngine->EntriesOf(cHolder, kClaw))
                            text += std::format("{} '{}' x{} quest {}; ", cName, cEntry.ExtraName, cEntry.Count, cEntry.IsQuestItem);
                    if (!PlayerCopies(host).empty())
                        for (const auto& cEntry : host.EntriesOf(PlayerCopies(host)[0], kClaw))
                            text += std::format("host's copy '{}' x{}; ", cEntry.ExtraName, cEntry.Count);
                    return text;
                });
    party.Until([&] { return guest.CountOf(FakeEngine::kPlayer, 0x00093B08) == 0 && host.CountOf(PlayerCopies(host)[0], 0x00093B08) == 0; },
                "the stale mirror is gone from the guest and its copy");
    CHECK(guest.CountOf(FakeEngine::kPlayer, kSword) == 0);
}

// Seen 2026-12-05 (guest-theft-bounty-message): the host's drop beside a bystander started WIRemoveItem02 (18965),
// whose Item alias is filled from the story event with the dropped reference; the guest's pickup made it the party's.
SCENARIO("A player's drop a quest started by the drop takes stays its finder's own", "[party-items]")
{
    static constexpr uint32_t kCell = 0x00031D2E;
    Party party(1, [](FakeEngine& aEngine) {
        aEngine.Actors.at(FakeEngine::kPlayer).Cell = kCell;
        aEngine.LoadCell(kCell);
        aEngine.FormNames[kSword] = "Iron Sword";
    });
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; }, "each game has the other's player");
    Inventory::Entry sword;
    sword.BaseId = GameId(0, kSword);
    sword.Count = 1;
    const auto cDropsForQuest = [&] {
        party.As(party.Host(), [&] {
            const uint32_t cId = 0xFF000000 | host.CreateLoose(sword, kCell)->BaseId;
            host.Loose.at(cId).Alias = FakeEngine::AliasStack{0x18965, 0, false, 3, PartyItems::cPlayerDropEvent};
        });
    };
    WHEN("the guest picks it up")
    {
        cDropsForQuest();
        party.Until([&] { return guest.Loose.size() == 1; }, "the sword lies in the guest's world");
        party.As(party.Guest(), [&] { guest.PicksUp(guest.Loose.begin()->first); });
        party.Until([&] { return host.CountOf(PlayerCopies(host)[0], kSword) == 1 && guest.CountOf(FakeEngine::kPlayer, kSword) == 1; },
                    "the guest and its copy on the host carry the sword", [&] { return Swords({&party.Host(), &party.Guest()}); });
        THEN("it is the guest's own: the host's player has none, nobody's is tagged")
        {
            const auto cUntil = GameClock::Now() + std::chrono::milliseconds(300);
            party.Until([&] { return GameClock::Now() > cUntil; }, "a while passes");
            INFO(Swords({&party.Host(), &party.Guest()}));
            CHECK(host.CountOf(FakeEngine::kPlayer, kSword) == 0);
            CHECK(guest.CountOf(PlayerCopies(guest)[0], kSword) == 0);
            CHECK(PartyCopies(guest, FakeEngine::kPlayer) == 0);
            CHECK(PartyCopies(host, PlayerCopies(host)[0]) == 0);
        }
    }
    WHEN("the host's player picks it up")
    {
        cDropsForQuest();
        party.As(party.Host(), [&] { host.PicksUp(host.Loose.begin()->first); });
        party.Until([&] { return guest.CountOf(PlayerCopies(guest)[0], kSword) == 1; }, "the guest's copy of the host carries the sword");
        THEN("it is the host's own: the guest gets no mirror")
        {
            const auto cUntil = GameClock::Now() + std::chrono::milliseconds(300);
            party.Until([&] { return GameClock::Now() > cUntil; }, "a while passes");
            INFO(Swords({&party.Host(), &party.Guest()}));
            CHECK(guest.CountOf(FakeEngine::kPlayer, kSword) == 0);
            CHECK(PartyCopies(host, FakeEngine::kPlayer) == 0);
        }
    }
}

// Seen 2026-12-06 (duo, WIRemoveItem02): Orgnar picked the host's dropped dagger up and his quest's script handed it
// back; the guest got a copy as the story's gift.
SCENARIO("A player's drop a quest's script hands back is no gift: nobody else gets a copy", "[party-items]")
{
    static constexpr uint32_t kOrgnar = 0x00013479;
    static constexpr uint32_t kCell = 0x00031D2E;
    Party party(1, [](FakeEngine& aEngine) {
        aEngine.Actors.at(FakeEngine::kPlayer).Cell = kCell;
        aEngine.LoadCell(kCell);
        aEngine.FormNames[kSword] = "Iron Sword";
    });
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; }, "each game has the other's player");
    uint32_t orgnar = 0;
    party.As(party.Host(), [&] {
        orgnar = host.LoadNpc(kOrgnar, kCell, {30.f, 40.f, 0.f});
        host.AliasCreatesIn(orgnar, kSword, {.Quest = 0x18965, .Stage = 0, .QuestObject = false, .FillType = 3, .QuestEvent = PartyItems::cPlayerDropEvent});
    });
    party.Until([&] { return guest.CopiesOf(kOrgnar).size() == 1 && guest.CountOf(guest.CopiesOf(kOrgnar)[0], kSword) == 1; }, "the guest sees Orgnar hold it");
    party.As(party.Host(), [&] { host.QuestMovesStack(orgnar, FakeEngine::kPlayer, kSword, 1); });
    party.Until([&] { return guest.CountOf(PlayerCopies(guest)[0], kSword) == 1; }, "the guest's copy of the host carries the sword");
    const auto cUntil = GameClock::Now() + std::chrono::milliseconds(300);
    party.Until([&] { return GameClock::Now() > cUntil; }, "a while passes");
    INFO(Swords({&party.Host(), &party.Guest()}));
    CHECK(host.CountOf(FakeEngine::kPlayer, kSword) == 1);
    CHECK(guest.CountOf(FakeEngine::kPlayer, kSword) == 0);
    CHECK(host.CountOf(PlayerCopies(host)[0], kSword) == 0);
    CHECK(PartyCopies(host, FakeEngine::kPlayer) == 0);
}

SCENARIO("A guest picks up a quest object: the party holds the quest item, every player carries it", "[party-items]")
{
    static constexpr uint32_t kClaw = 0x00039647; // the Golden Claw, MS13's GoldenClaw alias holding it
    static constexpr uint32_t kCell = 0x00031D2E;
    Party party(1, [](FakeEngine& aEngine) {
        aEngine.Actors.at(FakeEngine::kPlayer).Cell = kCell;
        aEngine.LoadCell(kCell);
        aEngine.FormNames[kClaw] = "Golden Claw";
    });
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; }, "each game has the other's player");
    Inventory::Entry claw;
    claw.BaseId = GameId(0, kClaw);
    claw.Count = 1;
    party.As(party.Host(), [&] {
        const uint32_t cId = 0xFF000000 | host.CreateLoose(claw, kCell)->BaseId;
        host.Loose.at(cId).QuestObject = true;
    });
    party.Until([&] { return guest.Loose.size() == 1; }, "the claw lies in the guest's world");
    party.As(party.Guest(), [&] { guest.PicksUp(guest.Loose.begin()->first); });

    const auto cClaws = [&] {
        return std::format("host player {} (quest {}), host's copy {}, guest player {}, guest's copy {}", host.CountOf(FakeEngine::kPlayer, kClaw),
                           std::ranges::count_if(host.EntriesOf(FakeEngine::kPlayer, kClaw), [](const auto& e) { return e.IsQuestItem; }),
                           host.CountOf(PlayerCopies(host)[0], kClaw), guest.CountOf(FakeEngine::kPlayer, kClaw), guest.CountOf(PlayerCopies(guest)[0], kClaw));
    };
    const auto cOneEach = [&] {
        return host.CountOf(FakeEngine::kPlayer, kClaw) == 1 && host.CountOf(PlayerCopies(host)[0], kClaw) == 1 &&
               guest.CountOf(FakeEngine::kPlayer, kClaw) == 1 && guest.CountOf(PlayerCopies(guest)[0], kClaw) == 1;
    };
    party.Until(cOneEach, "every player and copy carries one claw", cClaws);
    THEN("the host's player holds the quest item, and it stays one each")
    {
        CHECK(std::ranges::count_if(host.EntriesOf(FakeEngine::kPlayer, kClaw), [](const auto& e) { return e.IsQuestItem; }) == 1);
        // The item menu shows the holder's stack by its own name (InventoryEntryData::GetName 16018): tagged too.
        for (FakeEngine* pGame : {&host, &guest})
            for (const auto& cEntry : pGame->EntriesOf(FakeEngine::kPlayer, kClaw))
                CHECK(cEntry.ExtraName == "[Q] Golden Claw");
        const auto cUntil = GameClock::Now() + std::chrono::milliseconds(300);
        party.Until([&] { return GameClock::Now() > cUntil; }, "a while passes");
        CHECK(cOneEach());
        INFO(cClaws());
    }
}

SCENARIO("A quest object held from the save gets its tag when the party forms", "[party-items]")
{
    static constexpr uint32_t kClaw = 0x00039647; // the Golden Claw, MS13's GoldenClaw alias holding it
    Party party(1, [](FakeEngine& aEngine) { aEngine.FormNames[kClaw] = "Golden Claw"; }, false);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Host(), [&] {
        ScopedInventoryOverride _; // the save's: no arrival
        host.AliasCreatesIn(FakeEngine::kPlayer, kClaw, {0x39645, 30, true});
    });
    party.Join(party.Guest());
    const auto cNamed = [&](FakeEngine& aGame) {
        const auto cEntries = aGame.EntriesOf(FakeEngine::kPlayer, kClaw);
        return cEntries.size() == 1 && cEntries[0].ExtraName == "[Q] Golden Claw";
    };
    party.Until([&] { return cNamed(host) && cNamed(guest); }, "both players' claws read \"[Q] Golden Claw\"");
    CHECK(host.EntriesOf(FakeEngine::kPlayer, kClaw)[0].IsQuestItem);
    CHECK(host.AliasStacks.contains({FakeEngine::kPlayer, kClaw}));
}

SCENARIO("Tempering or enchanting a party item improves every player's copy", "[party-items]")
{
    Party party(1, SmokeWorld);
    NameSword(party);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    const auto cGames = {&party.Host(), &party.Guest()};
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; }, "each game has the other's player");
    party.As(party.Host(), [&] { // the party's sword, as a quest alias's mirror reads
        Inventory::Entry tagged;
        tagged.BaseId = GameId(0, kSword);
        tagged.Count = 1;
        tagged.ExtraName = kTagged;
        host.GetsItem(FakeEngine::kPlayer, tagged);
    });
    party.Until([&] { return AllCarry(cGames, 1); }, "every player carries the party's sword", [&] { return Swords(cGames); });

    // Every player's and copy's party sword, as (health, enchantment).
    const auto cImproved = [&](float aHealth, uint32_t aEnchantment) {
        for (World* pGame : cGames)
        {
            const FakeEngine& cEngine = Party::Engine(*pGame);
            std::vector<uint32_t> holders = PlayerCopies(cEngine);
            holders.push_back(FakeEngine::kPlayer);
            for (const uint32_t cHolder : holders)
            {
                const auto cStacks = cEngine.EntriesOf(cHolder, kSword);
                if (cStacks.size() != 1 || cStacks[0].ExtraName != kTagged || cStacks[0].ExtraHealth != aHealth ||
                    cStacks[0].ExtraEnchantId.BaseId != aEnchantment)
                    return false;
            }
        }
        return true;
    };
    const auto cDescribe = [&] {
        std::string text;
        for (World* pGame : cGames)
            for (const auto& cStack : Party::Engine(*pGame).EntriesOf(FakeEngine::kPlayer, kSword))
                text += std::format("[{} x{} health {} ench {:X}] ", cStack.ExtraName, cStack.Count, cStack.ExtraHealth, cStack.ExtraEnchantId.BaseId);
        return text;
    };
    Inventory::Entry sword = guest.EntriesOf(FakeEngine::kPlayer, kSword).at(0);
    party.As(party.Guest(), [&] { guest.Improves(FakeEngine::kPlayer, sword, [](Inventory::Entry& aSword) { aSword.ExtraHealth = 1.2f; }); });
    party.Until([&] { return cImproved(1.2f, 0); }, "the guest tempered it: every copy is tempered", cDescribe);

    sword = host.EntriesOf(FakeEngine::kPlayer, kSword).at(0);
    party.As(party.Host(), [&] {
        host.Improves(FakeEngine::kPlayer, sword, [](Inventory::Entry& aSword) {
            aSword.ExtraEnchantId = GameId(0, 0x4605A);
            aSword.ExtraEnchantCharge = 1000;
        });
    });
    party.Until([&] { return cImproved(1.2f, 0x4605A); }, "the host enchanted it: every copy is enchanted", cDescribe);
}

SCENARIO("A quest's gold reward goes to the party's purse, not a gift", "[party-items][purse]")
{
    // quest-gold-turn-in-host (Skyrim 2026-10-31): Lucan's 400 gold, given by the quest's script, was taken back as
    // "[P] Gold", a new party item, and reached no one's purse.
    constexpr uint32_t kGold = 0x0000000F;
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; },
                "each game has the other's player");
    const int32_t cBefore = host.CountOf(FakeEngine::kPlayer, kGold);
    const auto cTaggedGold = [](const FakeEngine& acEngine) {
        return std::ranges::any_of(acEngine.EntriesOf(FakeEngine::kPlayer, kGold),
                                   [](const auto& acEntry) { return acEntry.ExtraName.starts_with("[Q] "); });
    };

    party.As(party.Host(), [&] { host.QuestGivesItem(FakeEngine::kPlayer, kGold, 400); });
    party.Until([&] { return host.CountOf(FakeEngine::kPlayer, kGold) == cBefore + 400 &&
                             guest.CountOf(FakeEngine::kPlayer, kGold) == cBefore + 400; },
                "every player carries the reward as the party's gold",
                [&] { return std::format("host {}, guest {}", host.CountOf(FakeEngine::kPlayer, kGold), guest.CountOf(FakeEngine::kPlayer, kGold)); });
    CHECK_FALSE(cTaggedGold(host));
    CHECK_FALSE(cTaggedGold(guest));
}

SCENARIO("A guest's story gift it wears stays its own, worn; the host's player gets a copy", "[party-items]")
{
    Party party(1, SmokeWorld);
    NameSword(party);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; }, "each game has the other's player");
    party.As(party.Guest(), [&] {
        guest.QuestGivesItem(FakeEngine::kPlayer, kSword, 1);
        guest.Equips(FakeEngine::kPlayer, kSword);
    });
    party.Until([&] { return host.CountOf(FakeEngine::kPlayer, kSword) == 1; }, "the host's player gets its own copy");
    const auto cStacks = guest.EntriesOf(FakeEngine::kPlayer, kSword);
    REQUIRE(cStacks.size() == 1);
    CHECK(cStacks[0].ExtraName.empty());
    CHECK(cStacks[0].IsWorn());
    CHECK(cStacks[0].Count == 1);
}

SCENARIO("A quest's script dresses a player: every player gets the clothes and wears them", "[party-items]")
{
    // Alternate Start's start choice: Player.EquipItem(ClothesFineClothes01) on the host's player (playtest 2026-11-23).
    constexpr uint32_t kClothes = 0x000CEE80;
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    for (FakeEngine* pEngine : {&host, &guest})
    {
        pEngine->FormNames[kClothes] = "Fine Clothes";
        pEngine->ItemForms[kClothes] = {FakeEngine::kArmor, 0x4}; // body
    }
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; }, "each game has the other's player");
    // On the host's player, or (rule 2) on the guest's copy: the script ran for the guest.
    const bool cOnGuest = GENERATE(false, true);
    CAPTURE(cOnGuest);
    party.As(party.Host(), [&] { host.QuestEquipsItem(cOnGuest ? PlayerCopies(host)[0] : FakeEngine::kPlayer, kClothes); });
    const auto cWears = [&](const FakeEngine& acEngine, uint32_t aActor = FakeEngine::kPlayer) {
        return std::ranges::any_of(acEngine.Worn(aActor), [](const auto& acWorn) { return std::get<1>(acWorn) == kClothes; });
    };
    party.Until([&] { return host.CountOf(FakeEngine::kPlayer, kClothes) == 1 && guest.CountOf(FakeEngine::kPlayer, kClothes) == 1 && cWears(host) &&
                             cWears(guest) && cWears(host, PlayerCopies(host)[0]) && cWears(guest, PlayerCopies(guest)[0]); },
                "both players carry their own Fine Clothes and wear them, and so do their copies",
                [&] {
                    return std::format("host carries {}, wears {}; guest carries {}, wears {}; copies wear {} {}", host.CountOf(FakeEngine::kPlayer, kClothes),
                                       cWears(host), guest.CountOf(FakeEngine::kPlayer, kClothes), cWears(guest), cWears(host, PlayerCopies(host)[0]),
                                       cWears(guest, PlayerCopies(guest)[0]));
                });
    // The player can take it off (no forced equip).
    CHECK_FALSE(guest.Actors.at(FakeEngine::kPlayer).ForcedWorn.contains(kClothes));
}

SCENARIO("A guest's pickup of an item a quest counts is heard by the host's player's alias that watches it", "[party-items][item-events]")
{
    // A collect quest's player alias (AddInventoryEventFilter + OnItemAdded) hears only 0x14's items in Skyrim: a guest's
    // copy is in no alias (RelayEvent 54033). The host raises the event for the guest's own change, run for that guest.
    static constexpr uint32_t kNirnroot = 0x00059B86;
    constexpr uint32_t kWatching = 0xA1, kUnfiltered = 0xA2;
    static constexpr uint32_t kChest = 0x1A001;
    Party party(1, [](FakeEngine& aEngine) {
        SmokeWorld(aEngine);
        aEngine.References[kChest] = {.Cell = aEngine.Actors.at(FakeEngine::kPlayer).Cell, .Items = {{kNirnroot, 2}}};
    });
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Host(), [&] {
        host.PlayerAliasFilters[kWatching] = {kNirnroot};
        host.PlayerAliasFilters[kUnfiltered] = {};
    });
    party.Until([&] { return PlayerCopies(host).size() == 1; }, "the host has the guest's player");
    const uint32_t cCopy = PlayerCopies(host)[0];

    party.As(party.Guest(), [&] {
        guest.GetsItem(FakeEngine::kPlayer, kSword, 1); // nobody watches it
        guest.GetsItem(FakeEngine::kPlayer, kNirnroot, 3);
    });
    party.Until([&] { return !host.AliasItemEvents.empty(); }, "the watching alias hears the guest's Nirnroot");
    REQUIRE(host.AliasItemEvents.size() == 1);
    CHECK(host.AliasItemEvents[0].Alias == kWatching);
    CHECK(host.AliasItemEvents[0].Item == kNirnroot);
    CHECK(host.AliasItemEvents[0].Count == 3);
    CHECK(host.AliasItemEvents[0].Cause == cCopy); // its script's "player" is the guest's character
    CHECK(host.AliasItemEvents[0].CauseCarries == 3); // raised once the copy carries them

    WHEN("the guest hands two in")
    {
        party.As(party.Guest(), [&] { guest.LosesItem(FakeEngine::kPlayer, kNirnroot, 2); });
        party.Until([&] { return host.AliasItemEvents.size() == 2; }, "the alias hears the removal");
        CHECK(host.AliasItemEvents[1].Count == -2);
        CHECK(host.AliasItemEvents[1].CauseCarries == 1);
    }
    WHEN("the guest takes two from a chest")
    {
        Inventory::Entry roots;
        roots.BaseId = GameId(0, kNirnroot);
        roots.Count = 2;
        party.As(party.Guest(), [&] { REQUIRE(ContainerTransfers::Propose(party.Guest(), kChest, FakeEngine::kPlayer, roots)); });
        party.Until([&] { return host.AliasItemEvents.size() == 2; }, "the alias hears the take");
        CHECK(host.AliasItemEvents[1].Count == 2);
        CHECK(host.AliasItemEvents[1].CauseCarries == 5);
    }
    WHEN("the host's own player picks one")
    {
        party.As(party.Host(), [&] { host.GetsItem(FakeEngine::kPlayer, kNirnroot, 1); });
        const auto cUntil = GameClock::Now() + std::chrono::milliseconds(300);
        party.Until([&] { return GameClock::Now() > cUntil; }, "a while passes");
        CHECK(host.AliasItemEvents.size() == 1); // its engine raises its own
    }
}

SCENARIO("A script takes the party's item from a player: nobody carries it", "[party-items]")
{
    // RemoveItem with no list (a quest's script, the console) takes the named stack once no loose one is left (16059).
    for (const bool cByGuest : {false, true})
    {
        DYNAMIC_SECTION((cByGuest ? "from the guest's player" : "from the host's player"))
        {
            Party party(1, SmokeWorld);
            NameSword(party);
            FakeEngine& host = Party::Engine(party.Host());
            FakeEngine& guest = Party::Engine(party.Guest());
            const auto cGames = {&party.Host(), &party.Guest()};
            party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1; }, "each game has the other's player");
            party.As(party.Host(), [&] {
                Inventory::Entry tagged;
                tagged.BaseId = GameId(0, kSword);
                tagged.Count = 1;
                tagged.ExtraName = kTagged;
                host.GetsItem(FakeEngine::kPlayer, tagged);
            });
            party.Until([&] { return AllCarry(cGames, 1); }, "every player carries the party's sword", [&] { return Swords(cGames); });

            World& taker = cByGuest ? party.Guest() : party.Host();
            party.As(taker, [&] { Party::Engine(taker).LosesItem(FakeEngine::kPlayer, kSword, 1); });
            party.Until([&] { return AllCarry(cGames, 0) && AllCarryPlain(cGames, 0); }, "nobody carries the party's sword",
                        [&] { return Swords(cGames); });
        }
    }
}

SCENARIO("A guest sells the party's item to a merchant: the host's merchant holds the real one", "[party-items]")
{
    // party-item-sold-guest: the sale's removal names the merchant (BarterMenu__ItemSelect); the host puts its real stack there.
    Party party(1, SmokeWorld);
    NameSword(party);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    const auto cGames = {&party.Host(), &party.Guest()};
    uint32_t merchant = 0;
    party.As(party.Host(), [&] { merchant = host.LoadNpc(0x13BA1, 0x31D2E, {}); });
    party.Until([&] { return PlayerCopies(host).size() == 1 && PlayerCopies(guest).size() == 1 && guest.CopiesOf(0x13BA1).size() == 1; },
                "each game has the other's player and the guest has Belethor");
    const uint32_t cCopy = guest.CopiesOf(0x13BA1)[0];
    Inventory::Entry tagged;
    tagged.BaseId = GameId(0, kSword);
    tagged.Count = 1;
    tagged.ExtraName = kTagged;
    party.As(party.Host(), [&] { host.GetsItem(FakeEngine::kPlayer, tagged); });
    party.Until([&] { return AllCarry(cGames, 1); }, "every player carries the party's sword", [&] { return Swords(cGames); });

    party.As(party.Guest(), [&] { guest.Sells(FakeEngine::kPlayer, tagged, cCopy); });
    const auto cHeld = [&] { return Swords(cGames) + std::format("merchant {} copy {}", PartyCopies(host, merchant), PartyCopies(guest, cCopy)); };
    party.Until([&] { return AllCarry(cGames, 0) && PartyCopies(host, merchant) == 1 && PartyCopies(guest, cCopy) == 1; },
                "nobody carries the party's sword, the host's merchant holds it to buy back", cHeld);

    SECTION("the seller buys it back: the party's again, the merchant's gone")
    {
        party.As(party.Guest(), [&] { guest.Buys(FakeEngine::kPlayer, tagged, cCopy); });
        party.Until([&] { return AllCarry(cGames, 1) && PartyCopies(host, merchant) == 0 && PartyCopies(guest, cCopy) == 0; },
                    "every player carries the party's sword once, no merchant holds it", cHeld);
        CHECK(host.CountOf(FakeEngine::kPlayer, kSword) == 1);
    }
}
