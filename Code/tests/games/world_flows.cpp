// World-state sync across games (docs/design/world-state-sync.md): the host's world decides; a guest's player's
// changes are proposals the host's world takes; a cell a guest loads gets the host's state there. The checksum is
// Party::Differences: every reference in a cell two games have loaded is the same.
#include "Fixtures.h"

#include <world/LockChangeEvent.h>

namespace
{
constexpr uint32_t kSinkhole = 0x0009C5E1;      // another cell
constexpr uint32_t kDoor = 0x0001A002;          // a locked door in kSmoke (level 25)
constexpr uint32_t kGate = 0x0001A003;          // another locked door there
constexpr uint32_t kChest = 0x0001A001;         // a chest in kSmoke: 50 gold
constexpr uint32_t kSinkholeChest = 0x0001B001; // a chest in kSinkhole: 10 gold
constexpr uint32_t kGold = 0x0000000F;
constexpr uint32_t kSweetroll = 0x00064B3D;
constexpr uint32_t kInnDoor = 0x0001A004;    // an unlocked door in kSmoke
constexpr uint32_t kTimesAsked = 0x0003F1D6; // a global the host's quests count with
constexpr uint32_t kBreezehome = 0x000165A8;  // a house's cell, unowned until bought
constexpr uint32_t kPlayerFaction = 0x00000DB1;
constexpr uint32_t kHorse = 0x00068D74;       // the Whiterun stable's horse, placed in kSmoke
constexpr uint32_t kHorseBase = 0x00068D6D;
constexpr uint32_t kFarHorse = 0x00068D75;    // another stable's, placed in kSinkhole
constexpr uint32_t kHouseDoor = 0x0001A6F5;   // a load door in kSmoke with no lock of its own: kHouseInside's
constexpr uint32_t kHouseInside = 0x00016607; // its other side, in an interior nobody loads (persistent)
constexpr uint32_t kHouseCell = 0x000165B0;
constexpr uint32_t kShop = 0x000165B3;        // WhiterunBelethorsGeneralGoods: owned, not public
constexpr uint32_t kShopFaction = 0x00093B17; // its owner

// Each game's plugins: the same references; everyone has kSmoke loaded.
void Plugins(FakeEngine& aEngine)
{
    aEngine.References[kDoor] = {.Cell = kSmoke, .Locked = true, .LockLevel = 25};
    aEngine.References[kGate] = {.Cell = kSmoke, .Locked = true, .LockLevel = 50};
    aEngine.References[kChest] = {.Cell = kSmoke, .Items = {{kGold, 50}}};
    aEngine.References[kSinkholeChest] = {.Cell = kSinkhole, .Items = {{kGold, 10}}};
    aEngine.References[kInnDoor] = {.Cell = kSmoke, .Door = true};
    aEngine.References[kHouseDoor] = {.Cell = kSmoke, .Door = true, .LinkedDoor = kHouseInside};
    aEngine.References[kHouseInside] = {.Cell = kHouseCell, .Locked = true, .LockLevel = 50, .Door = true, .Persistent = true};
    aEngine.CellOwners[kBreezehome] = 0;
    aEngine.CellOwners[kShop] = kShopFaction;
    aEngine.PlaceNpc(kHorse, kHorseBase, kSmoke, {300.f, 0.f, 0.f});
    aEngine.PlaceNpc(kFarHorse, kHorseBase, kSinkhole, {});
    PlayerCell(aEngine, kSmoke);
}

void CheckInSync(Party& aParty)
{
    const auto cDifferences = aParty.Differences();
    for (const auto& cDifference : cDifferences)
        UNSCOPED_INFO(cDifference);
    CHECK(cDifferences.empty());
}
} // namespace

SCENARIO("The host's player picks a lock: it opens on the guest's game", "[world]")
{
    Party party(1, Plugins);
    party.As(party.Host(), [&] { Party::Engine(party.Host()).PlayerSetsLock(kDoor, false, 25); });
    party.Until([&] { return !Party::Engine(party.Guest()).References[kDoor].Locked; }, "the guest's door unlocks");
    CheckInSync(party);
}

SCENARIO("A house bought on the host's game is the party's on the guest's too", "[world][ownership]")
{
    // party-buys-house-host: HousePurchaseScript.PurchaseHouse makes the house's cell the player faction's.
    Party party(1, Plugins);
    party.As(party.Host(), [&] { Party::Engine(party.Host()).ScriptSetsCellOwner(kBreezehome, kPlayerFaction); });
    party.Until([&] { return Party::Engine(party.Guest()).CellOwners[kBreezehome] == kPlayerFaction; },
                "the guest's game shows Breezehome the player faction's");
}

SCENARIO("A shopkeeper opens their shop on the host's game: a guest in it is no trespasser", "[world][crime]")
{
    // dialogue-guest-barter-earns-speech: the guest's player trespassed in Belethor's open shop, so his copy only said
    // its trespass greeting. His door's unlock opens the cell (12981, crime.md "An open shop").
    Party party(1, Plugins);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Host(), [&] { host.LoadCell(kShop); });
    WHEN("the shop opens while the guest is elsewhere")
    {
        party.As(party.Host(), [&] { host.OwnerUnlocksDoor(kShop); });
        party.Until([&] { return !guest.PlayerTrespasses(kShop); }, "the live row opens the guest's shop");
        CHECK(!host.PlayerTrespasses(kShop));
    }
    WHEN("the shop opened before the guest joined, and the guest walks in")
    {
        host.CellFlags[kShop] = 0x40; // no live row left to send
        CHECK(guest.PlayerTrespasses(kShop));
        guest.LoadCell(kShop);
        party.Until([&] { return !guest.PlayerTrespasses(kShop); }, "the shop's state opens it on the guest's game");
    }
    WHEN("the guest's game alone holds it open")
    {
        guest.CellFlags[kShop] = 0x40;
        guest.LoadCell(kShop);
        party.Until([&] { return guest.PlayerTrespasses(kShop); }, "the shop's state closes it again, as the host's");
    }
}

SCENARIO("A horse bought on the host's game is the party's on the guest's too", "[world][ownership]")
{
    // party-buys-horse-host: the stable's script makes the horse the player faction's (SetFactionOwner).
    Party party(1, Plugins);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    WHEN("the guest stands by the horse")
    {
        party.As(party.Host(), [&] { host.ScriptSetsActorOwner(kHorse, kPlayerFaction); });
        party.Until([&] { return guest.Actors.at(kHorse).Owner == kPlayerFaction; },
                    "the guest's game shows the horse the player faction's");
        AND_WHEN("the host's script makes it no one's again")
        {
            party.As(party.Host(), [&] { host.ScriptSetsActorOwner(kHorse, 0); });
            party.Until([&] { return guest.Actors.at(kHorse).Owner == 0; }, "the guest's horse is no one's");
        }
    }
    WHEN("the guest is elsewhere, and goes to that stable later")
    {
        party.As(party.Host(), [&] {
            host.LoadCell(kSinkhole);
            host.ScriptSetsActorOwner(kFarHorse, kPlayerFaction);
        });
        // A marker after it: the guest has had every change the host sent before.
        party.As(party.Host(), [&] { host.PlayerSetsLock(kGate, false, 50); });
        party.Until([&] { return !guest.References[kGate].Locked; }, "the marker reaches the guest");
        guest.LoadCell(kSinkhole);
        party.Until([&] { return guest.Actors.at(kFarHorse).Owner == kPlayerFaction; },
                    "the stable's state gives the guest's horse the player faction");
    }
}

SCENARIO("A guest picks a lock: the host's world takes it, and it comes back as the host's", "[world]")
{
    Party party(1, Plugins);
    party.As(party.Guest(), [&] { Party::Engine(party.Guest()).PlayerSetsLock(kDoor, false, 25); });
    party.Until([&] { return !Party::Engine(party.Host()).References[kDoor].Locked; }, "the host's door unlocks");
    THEN("the host's game recorded it as its own change") CHECK(Party::Engine(party.Host()).Changed.contains(kDoor));
    CheckInSync(party);
}

SCENARIO_METHOD(PartyOfTwo<Plugins>, "The host's player locks a door: the guest's locks at its level, and the guest's unlocking reaches the host", "[world]")
{
    party.As(party.Host(), [&] { host.PlayerSetsLock(kInnDoor, true, 50); });
    party.Until([&] { return guest.References[kInnDoor].Locked && guest.References[kInnDoor].LockLevel == 50; },
                "the guest's door locks at level 50");
    party.As(party.Guest(), [&] { guest.PlayerSetsLock(kInnDoor, false, 50); });
    party.Until([&] { return !host.References[kInnDoor].Locked; }, "the host's door unlocks");
    CheckInSync(party);
}

SCENARIO("A guest's world changing a lock is no proposal", "[world]")
{
    Party party(1, Plugins);
    WHEN("the guest's world (a script, a cell load) locks the door, then its player picks the gate")
    {
        party.As(party.Guest(),
                 [&] { party.Guest().GetDispatcher().trigger(LockChangeEvent(kDoor, false, 0, false)); });
        party.As(party.Guest(), [&] { Party::Engine(party.Guest()).PlayerSetsLock(kGate, false, 50); });
        party.Until([&] { return !Party::Engine(party.Host()).References[kGate].Locked; }, "the host's gate unlocks");
        THEN("the host's door stays locked") CHECK(Party::Engine(party.Host()).References[kDoor].Locked);
    }
}

SCENARIO("A guest takes gold from a chest: the host's chest holds what the guest's does", "[world]")
{
    Party party(1, Plugins);
    party.As(party.Guest(), [&] { Party::Engine(party.Guest()).PlayerSetsItems(kChest, kGold, 40); });
    party.Until([&] { return Party::Engine(party.Host()).References[kChest].Items[kGold] == 40; },
                "the host's chest holds 40");
    CheckInSync(party);
}

SCENARIO_METHOD(PartyOfTwo<Plugins>, "The host puts items in a chest: the guest's holds them, and the guest's taking them reaches the host", "[world]")
{
    const auto cRolls = [](const FakeEngine& acEngine) {
        const auto& cItems = acEngine.References.at(kChest).Items;
        return cItems.contains(kSweetroll) ? cItems.at(kSweetroll) : 0;
    };
    REQUIRE(cRolls(host) == 0);
    party.As(party.Host(), [&] { host.PlayerSetsItems(kChest, kSweetroll, 2); });
    party.Until([&] { return cRolls(guest) == 2; }, "the guest's chest holds 2");
    CHECK(cRolls(host) == 2);
    party.As(party.Guest(), [&] { guest.PlayerSetsItems(kChest, kSweetroll, 0); });
    party.Until([&] { return cRolls(host) == 0; }, "the host's chest holds none");
    CheckInSync(party);
}

SCENARIO_METHOD(PartyOfTwo<Plugins>, "A cell a guest never loaded: the host's changes there arrive when it loads it", "[world]")
{
    party.As(party.Host(), [&] {
        host.LoadCell(kSinkhole);
        host.PlayerSetsItems(kSinkholeChest, kGold, 3);
    });
    // A marker after it: the guest has had every change the host sent before.
    party.As(party.Host(), [&] { host.PlayerSetsLock(kGate, false, 50); });
    party.Until([&] { return !guest.References[kGate].Locked; }, "the marker reaches the guest");
    REQUIRE(guest.References[kSinkholeChest].Items[kGold] == 10); // not in memory there: not applied

    WHEN("the guest loads the cell")
    {
        guest.LoadCell(kSinkhole);
        party.Until([&] { return guest.References[kSinkholeChest].Items[kGold] == 3; },
                    "the cell's state reaches the guest");
        CheckInSync(party);
    }
}

SCENARIO_METHOD(PartyOfTwo<Plugins>, "A guest away while the host changes things gets them when it joins again", "[world]")
{
    party.Leave(party.Guest());
    party.As(party.Host(), [&] {
        host.PlayerSetsLock(kDoor, false, 25);
        host.PlayerSetsItems(kChest, kGold, 7);
    });
    party.Frame();
    REQUIRE(guest.References[kDoor].Locked);

    WHEN("it joins again, its loaded cells ask for the host's state")
    {
        party.Join(party.Guest());
        party.Until([&] { return !guest.References[kDoor].Locked && guest.References[kChest].Items[kGold] == 7; },
                    "the host's changes reach the rejoined guest");
        CheckInSync(party);
    }
}

SCENARIO("A load door the host's NPC unlocked while a guest was away is unlocked when it joins again", "[world]")
{
    // late-join-gets-load-door-lock: the lock and its change are the inside door's (19512, 20223), in a cell the
    // guest has not loaded; the rows of the door the guest stands by must carry it.
    Party party(1, Plugins);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());

    party.Leave(party.Guest());
    party.As(party.Host(), [&] { host.SetLock(kHouseDoor, false, 50); }); // its owner's unlock (39105)
    party.Frame();
    REQUIRE(guest.ObjectIsLocked(kHouseDoor));

    WHEN("it joins again, its loaded cells ask for the host's state")
    {
        party.Join(party.Guest());
        party.Until([&] { return !guest.ObjectIsLocked(kHouseDoor); }, "the house's door unlocks on the rejoined guest");

        THEN("the owner's lock while it is joined reaches it too")
        {
            party.As(party.Host(), [&] { host.SetLock(kHouseDoor, true, 50); });
            party.Until([&] { return guest.ObjectIsLocked(kHouseDoor); }, "the house's door locks on the guest");
        }
    }
}

SCENARIO("A load door a guest unlocked while away is the host's again when it joins", "[world]")
{
    // The review of PR #87: the guest's change is on the inside door, in a cell it has not loaded; its request for the
    // outside door's cell must name the door so the host's lock comes back.
    Party party(1, Plugins);
    FakeEngine& guest = Party::Engine(party.Guest());

    party.Leave(party.Guest());
    guest.SetLock(kHouseDoor, false, 50); // its own world, while away
    REQUIRE_FALSE(guest.ObjectIsLocked(kHouseDoor));

    party.Join(party.Guest());
    party.Until([&] { return guest.ObjectIsLocked(kHouseDoor); }, "the rejoined guest's door is locked as the host's");
}

SCENARIO("Two guests: one's proposal reaches the other through the host", "[world]")
{
    Party party(2, Plugins);
    party.As(party.Guest(0), [&] { Party::Engine(party.Guest(0)).PlayerSetsItems(kChest, kGold, 25); });
    party.Until([&] { return Party::Engine(party.Guest(1)).References[kChest].Items[kGold] == 25; },
                "the other guest's chest holds 25");
    CheckInSync(party);
}

SCENARIO_METHOD(PartyOfTwo<Plugins>, "A guest opens a door: it opens on the host's game, and the host's closing reaches the guest", "[world]")
{
    party.Until([&] { return !host.CopiesOf().empty(); }, "the host's game has the guest's player");

    party.As(party.Guest(), [&] { guest.Activates(FakeEngine::kPlayer, kInnDoor); });
    party.Until([&] { return host.References.at(kInnDoor).Open; }, "the door opens on the host's game");

    party.As(party.Host(), [&] { host.Activates(FakeEngine::kPlayer, kInnDoor); });
    party.Until([&] { return !guest.References.at(kInnDoor).Open; }, "the host's closing it reaches the guest");
    CheckInSync(party);
}

SCENARIO("The host's globals reach the guests: at the join and as they change", "[world]")
{
    Party party(1, Plugins, false);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    host.SetGlobal(kTimesAsked, 3.f);

    party.Join(party.Guest());
    party.Until([&] { return guest.Globals[kTimesAsked] == 3.f; }, "a joining guest gets the host's global");
    host.SetGlobal(kTimesAsked, 7.f);
    party.Until([&] { return guest.Globals[kTimesAsked] == 7.f; }, "the host's change reaches it");
}

// global-reaches-guest: a guest's own write to a global (the console's set) stays its game's; the host's keeps its value.
SCENARIO_METHOD(PartyOfTwo<Plugins>, "A guest's own write to a global stays on its game and never reaches the host", "[world]")
{
    party.As(party.Host(), [&] { host.SetGlobal(kTimesAsked, 3.f); });
    party.Until([&] { return guest.Globals[kTimesAsked] == 3.f; }, "the host's value reaches the guest");

    party.As(party.Guest(), [&] { guest.SetGlobal(kTimesAsked, 7.f); });
    for (int i = 0; i < 20; ++i)
        party.Frame();
    THEN("the guest keeps its own value, the host its")
    {
        CHECK(guest.Globals[kTimesAsked] == 7.f);
        CHECK(host.Globals[kTimesAsked] == 3.f);
    }
}

SCENARIO("Quest writes reach guests whole and coalesced on the next frame", "[world][quests]")
{
    constexpr uint32_t kQuest = 0x36191;
    Party party(1, [=](FakeEngine& aEngine) {
        Plugins(aEngine);
        QuestState quest;
        quest.Id = GameId{0, kQuest};
        aEngine.Quests[kQuest] = quest;
    });
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    auto& quest = host.Quests.at(kQuest);
    quest.Flags = 1;
    quest.CurrentStage = 20;
    quest.DoneStages = {10, 20};
    host.QuestChanged(kQuest);
    quest.Objectives = {{20, 1}};
    host.QuestChanged(kQuest);
    quest.Aliases = {{3, GameId{0, 0x1A677}, false}};
    quest.Locations = {{4, GameId{0, 0x18A56}}};
    host.QuestChanged(kQuest);
    party.Until([&] { return guest.Quests.at(kQuest) == quest; }, "the stage, objectives and alias fills reach the guest");

    quest.Flags = 0x42;
    quest.Objectives.clear();
    quest.Aliases.clear();
    quest.Locations.clear();
    host.QuestChanged(kQuest);
    party.Until([&] { return guest.Quests.at(kQuest) == quest; }, "completion, failure and cleared aliases reach the guest");
}

SCENARIO("A door unlocked at a level on the host carries its lock level to a joining guest", "[world]")
{
    Party party(1, Plugins, false);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    // Host locks an unlocked door (200CAAC) at level 25, unlocks it, and opens it while the guest is away.
    party.As(party.Host(), [&] {
        host.SetLock(kInnDoor, true, 25);
        host.SetLock(kInnDoor, false, 25);
        host.SetOpen(kInnDoor, true);
    });

    party.Join(party.Guest());
    party.Until([&] { return guest.References.at(kInnDoor).Open; }, "the door's open state reaches the guest");
    CHECK_FALSE(guest.References.at(kInnDoor).Locked);
    CHECK(guest.References.at(kInnDoor).LockLevel == 25);
    CheckInSync(party);
}

SCENARIO("A guest's console spawns and reference edits route through the host and sync to the party", "[world][console]")
{
    constexpr uint32_t kCheeseWheel = 0x00064B33;
    constexpr uint32_t kLydiaBase = 0x000A2C8E;
    Party party(1, [=](FakeEngine& aEngine) {
        Plugins(aEngine);
        aEngine.NpcBases.insert(kLydiaBase);
    });
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopy(host) != 0; }, "the host has the guest's player");

    const auto cHasCreated = [](const FakeEngine& acEngine, uint32_t aBase) {
        return std::ranges::any_of(acEngine.References, [aBase](const auto& acPair) { return acPair.second.Base == aBase; });
    };
    const auto cOwnNpcCount = [](const FakeEngine& acEngine, uint32_t aBase) {
        return std::ranges::count_if(acEngine.Actors, [aBase](const auto& acPair) {
            return acPair.second.Base == aBase && !acPair.second.Copy;
        });
    };

    party.As(party.Guest(), [&] { guest.RunConsoleCommand("player.placeatme 64B33 1", FakeEngine::kPlayer); });
    party.Until([&] { return cHasCreated(host, kCheeseWheel) && cHasCreated(guest, kCheeseWheel); },
                "both games hold the placed item from the guest's console");

    party.As(party.Guest(), [&] { guest.RunConsoleCommand("player.placeatme A2C8E 1", FakeEngine::kPlayer); });
    party.Until([&] { return cOwnNpcCount(host, kLydiaBase) == 1 && guest.CopiesOf(kLydiaBase).size() == 1; },
                "the host owns the spawned NPC and the guest sees its copy");
    CHECK(cOwnNpcCount(guest, kLydiaBase) == 0);

    party.As(party.Guest(), [&] { guest.RunConsoleCommand("disable", kChest); });
    party.Until([&] { return host.References.at(kChest).Disabled && guest.References.at(kChest).Disabled; },
                "the host disables the chest and the guest follows");
    party.As(party.Guest(), [&] { guest.RunConsoleCommand("enable", kChest); });
    party.Until([&] { return !host.References.at(kChest).Disabled && !guest.References.at(kChest).Disabled; },
                "the host enables the chest and the guest follows");
    CheckInSync(party);
}

// dialogue-picker-gets-speech-experience (measured 2026-12-04): a guest's modpcmiscstat went to the host and raised the
// host's stat (console.md, "A guest's ModPCMiscStat and the PC commands").
SCENARIO_METHOD(PartyOfTwo<>, "A guest's console stat change is its own player's", "[world][console]")
{
    party.Until([&] { return PlayerCopy(host) != 0; }, "the host has the guest's player");

    party.As(party.Guest(), [&] { guest.RunConsoleCommand("modpcmiscstat \"Bribes\" 3"); });
    for (int i = 0; i < 30; ++i)
        party.Frame();
    CHECK(guest.MiscStats["Bribes"] == 3);
    CHECK(host.MiscStats["Bribes"] == 0);
}

SCENARIO("A guest's console teachword and unlockword teach its own player, not the host's", "[world][console]")
{
    constexpr uint32_t kFus = 0x13E22; // WordFus
    Party party(1, Plugins);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopy(host) != 0; }, "the host has the guest's player");

    party.As(party.Guest(), [&] {
        guest.RunConsoleCommand("player.teachword 13E22", FakeEngine::kPlayer);
        guest.RunConsoleCommand("player.unlockword 13E22", FakeEngine::kPlayer);
    });
    party.Run(500); // a route to the host would have landed by now
    CHECK(guest.WordsKnown.contains(kFus));
    CHECK(guest.WordsUnlocked.contains(kFus));
    CHECK_FALSE(host.WordsKnown.contains(kFus));
    CHECK_FALSE(host.WordsUnlocked.contains(kFus));
}

// client-beast-form-stays-client (duo 2026-12-05): the guest's `setstage 2BA16 100` went to the host, which started its own
// PlayerWerewolfQuest at the change back while the guest stayed a werewolf (console.md, "A guest's line on its own quest").
SCENARIO("A guest's console setstage on its own quest changes its own instance", "[world][console][system-quests]")
{
    constexpr uint32_t kPlayerWerewolfQuest = 0x2BA16;
    Party party(1, Plugins);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopy(host) != 0; }, "the host has the guest's player");

    // WerewolfChangeEffectScript's PlayerWerewolfQuest.Start(): the guest's own script started it, its own quest.
    party.As(party.Guest(), [&] {
        guest.StartsQuest(kPlayerWerewolfQuest);
        guest.OwnQuests.insert(kPlayerWerewolfQuest);
    });

    party.As(party.Guest(), [&] { guest.RunConsoleCommand("setstage 2BA16 100"); });
    party.Run(500); // a route to the host would have landed by now
    CHECK(guest.Quests[kPlayerWerewolfQuest].CurrentStage == 100);
    CHECK_FALSE(host.Quests[kPlayerWerewolfQuest].Flags & 1);
}

SCENARIO("A guest's Papyrus MoveTo on an NPC routes to the host and moves everyone's copy", "[world][scripts]")
{
    constexpr uint32_t kMarker = 0x0001C001;
    Party party(1, [=](FakeEngine& aEngine) {
        Plugins(aEngine);
        aEngine.References[kMarker] = {.Cell = kSmoke, .Position = {900.f, 200.f, 10.f}};
    });
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.CopiesOf(kHorseBase).size() == 1; }, "the guest has the horse's copy");
    const uint32_t cCopy = guest.CopiesOf(kHorseBase)[0];

    party.As(party.Guest(), [&] {
        guest.RunScript({.Class = "ObjectReference", .Function = "MoveTo", .Self = LocalForm{cCopy}, .Arguments = {LocalForm{kMarker}}},
                        0, false, true);
    });
    party.Until(
        [&] {
            const auto& cPos = host.Actors.at(kHorse).Position;
            const auto& cGuestPos = guest.Actors.at(cCopy).Position;
            return cPos[0] == 900.f && cPos[1] == 200.f && cPos[2] == 10.f &&
                   cGuestPos[0] == 900.f && cGuestPos[1] == 200.f && cGuestPos[2] == 10.f;
        },
        "the host moves its horse to the marker and the guest's copy follows");
}
