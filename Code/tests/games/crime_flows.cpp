#include "FakeCrime.h"
#include "FakeDialogue.h"
#include "Fixtures.h"
#include "Party.h"
#include <core/TransportService.h>
#include <core/SessionIds.h>

namespace
{
FakeCrime& Crime(World& aWorld)
{
    return aWorld.ctx().at<FakeCrime&>();
}
} // namespace

SCENARIO("Host bounty reaches every guest and corrects a local overwrite", "[crime]")
{
    Party party(2);
    auto& host = Crime(party.Host());
    host.Gold = {{GameId(0, 0x28170), 1000, 25, 25, 1000}, {GameId(0xFE, 0x100812), 0, 50, 50, 0}};
    party.Until([&] { return Crime(party.Guest()).Gold == host.Gold && Crime(party.Guest(1)).Gold == host.Gold; },
                "every guest receives the host's violent and nonviolent bounty");
    Crime(party.Guest()).Gold = {{GameId(0, 0x28170), 0, 9999}};
    party.Until([&] { return Crime(party.Guest()).Gold == host.Gold; },
                "a local native write cannot change party bounty");
    host.Gold.clear();
    party.Until([&] { return Crime(party.Guest()).Gold.empty() && Crime(party.Guest(1)).Gold.empty(); },
                "the native host's pardon clears every guest");
}

SCENARIO("A guest's witnessed theft shows the bounty line in every game", "[crime]")
{
    Party party(2);
    auto& host = Crime(party.Host());
    auto& guest = Crime(party.Guest());
    // Skyrim: 37679 writes the bounty and shows its HUD line on the host only (2026-11-10, guest-theft-bounty-message).
    host.JudgeAction = [&](uint32_t, const CrimeRequest&) {
        host.Gold = {{GameId(0, 0x267EA), 0, 5}};
        host.Reports.push_back({GameId(0, 0x267EA), 5});
        return false;
    };
    CrimeRequest theft;
    theft.Action = CrimeAction::Theft;
    theft.Item = GameId(0, 0x1397E);
    theft.Target = GameId(0, 0x1234);
    theft.Count = 1;
    guest.Actions.push_back(theft);
    const std::vector<CrimeReport> cLine{{GameId(0, 0x267EA), 5}};
    party.Until([&] { return guest.Shown == cLine && Crime(party.Guest(1)).Shown == cLine; },
                "the thief and the other guest show the host's bounty line");
    CHECK(guest.Gold == host.Gold);
    CHECK(host.Shown.empty()); // the host's engine showed it already
    for (int i = 0; i < 30; ++i)
        party.Frame();
    CHECK(guest.Shown.size() == 1);
}

SCENARIO("Guest crime actions go to the host engine once and its judgment returns", "[crime]")
{
    Party party;
    auto& host = Crime(party.Host());
    auto& guest = Crime(party.Guest());
    bool seen = false;
    host.JudgeAction = [&](uint32_t, const CrimeRequest&) {
        if (seen)
            host.Gold = {{GameId(0, 0x28170), 0, 37}};
        return false;
    };
    CrimeRequest theft;
    theft.Action = CrimeAction::Theft;
    theft.Item = GameId(0, 0xF);
    theft.Target = GameId(0, 0x1234);
    theft.Count = 37;
    guest.Actions.push_back(theft);
    party.Until([&] { return host.Judged.size() == 1; }, "the host engine receives the unseen crime proposal");
    CHECK(host.Gold.empty());
    CHECK(guest.Gold.empty());
    CHECK(host.Judged.front().first != FakeEngine::kPlayer); // the guest's actual copy, never the host's body
    seen = true;
    guest.Actions.push_back(theft);
    party.Until([&] { return !guest.Gold.empty(); }, "the host's witnessed result reaches the guest");
    CHECK(host.Judged.size() == 2);
    CHECK(guest.Gold == host.Gold);
}

SCENARIO("A guest's theft is judged after the witnesses looked, and what follows keeps its order", "[crime]")
{
    Party party;
    auto& host = Crime(party.Host());
    auto& guest = Crime(party.Guest());
    std::vector<std::pair<CrimeAction, uint32_t>> judged; // action, asks by then
    host.JudgeAction = [&](uint32_t, const CrimeRequest& acCrime) {
        judged.emplace_back(acCrime.Action, host.Asks);
        return false;
    };
    CrimeRequest theft;
    theft.Action = CrimeAction::Theft;
    theft.Item = GameId(0, 0xF);
    theft.Target = GameId(0, 0x1234);
    theft.Count = 1;
    CrimeRequest fine;
    fine.Action = CrimeAction::PayFine;
    fine.Target = GameId(0, 0x28170);

    guest.Actions.push_back(theft);
    guest.Actions.push_back(fine);
    party.Until([&] { return judged.size() == 2; }, "the host judges both");
    CHECK(judged[0].first == CrimeAction::Theft);
    CHECK(judged[0].second >= 3); // asked at the theft and on later frames: a detection pass answers late
    CHECK(judged[1].first == CrimeAction::PayFine);
}

namespace
{
// A guest steals from a chest, an NPC of the host's in the same cell; `aSees` is what the NPC's detection computes of
// each player (crime.md, "A hidden guest's theft judged by who sees the host").
struct WatchedTheft
{
    static constexpr uint32_t kCell = 0x00031D2E;
    Party party{1, [](FakeEngine& aEngine) {
                    aEngine.Actors.at(FakeEngine::kPlayer).Cell = kCell;
                    aEngine.LoadCell(kCell);
                }};
    FakeEngine& engine = Party::Engine(party.Host());
    FakeCrime& host = Crime(party.Host());
    uint32_t npc = 0, thief = 0;

    WatchedTheft(std::optional<int32_t> aSeesHost, std::optional<int32_t> aSeesGuest, bool aWait = true)
    {
        party.As(party.Host(), [&] { npc = engine.LoadNpc(0x00013479, kCell, {100.f, 0.f, 0.f}); });
        party.Agree("the NPC and the players' copies exist everywhere");
        std::optional<uint32_t> guestSession;
        party.As(party.Guest(), [&] { guestSession = Utils::GetSessionIdByFormId(FakeEngine::kPlayer); });
        party.As(party.Host(), [&] { thief = Utils::GetFormIdBySessionId(guestSession.value_or(0)); });
        REQUIRE(thief);
        if (aSeesHost)
            engine.SeesOf[FakeEngine::kPlayer][npc] = *aSeesHost;
        if (aSeesGuest)
            engine.SeesOf[thief][npc] = *aSeesGuest;
        CrimeRequest theft;
        theft.Action = CrimeAction::ContainerTheft;
        theft.Target = GameId(0, 0x539DD);
        CrimeItem gold;
        gold.Item.BaseId = GameId(0, 0xF);
        gold.Item.Count = 100;
        gold.Taking = true;
        theft.Items = {gold};
        Crime(party.Guest()).Actions.push_back(theft);
        party.Until([&] { return host.CrimeIds == 1; }, "the host judges the theft");
        if (aWait)
            party.Until([&] { return host.PendingCrimes.empty(); }, "the NPC looks at the thief on its next update");
    }
};
} // namespace

SCENARIO("A guest's hidden theft is not judged by who sees the host", "[crime][witness]")
{
    // guest-hidden-theft-host-seen (playtest 2026-11-22): the guest behind a closed door, the host at the bar.
    WatchedTheft theft(/*host*/ 34, /*guest*/ -18);
    CHECK(theft.host.Alarms.empty());
    CHECK_FALSE(theft.host.PartyIsCriminalTo(theft.npc));
}

SCENARIO("A guest's seen theft alarms the NPC that saw it, wherever the host is", "[crime][witness]")
{
    WatchedTheft theft(/*host*/ -18, /*guest*/ 34);
    CHECK(theft.host.Alarms == std::vector<uint32_t>{theft.npc});
    CHECK(theft.host.PartyIsCriminalTo(theft.npc));
}

SCENARIO("A witness with no state of the hidden guest yet waits for one, whatever it holds of the host", "[crime][witness]")
{
    // 39631 drops an unseen crime only once 37757 finds its state of the criminal (crime.md).
    WatchedTheft theft(/*host*/ 34, /*guest*/ std::nullopt, false);
    for (int i = 0; i < 10; ++i)
        theft.party.Frame();
    CHECK(theft.host.PendingCrimes.contains(theft.npc));
    CHECK(theft.host.Alarms.empty());
    theft.engine.SeesOf[theft.thief][theft.npc] = -18;
    theft.party.Until([&] { return theft.host.PendingCrimes.empty(); }, "the state arrives and the NPC judges");
    CHECK(theft.host.Alarms.empty());
    CHECK_FALSE(theft.host.PartyIsCriminalTo(theft.npc));
}

SCENARIO("A witness of a guest who left drops the crime and its place on the witness list", "[crime][witness]")
{
    WatchedTheft theft(/*host*/ 34, /*guest*/ std::nullopt, false);
    REQUIRE(theft.host.PartyIsCriminalTo(theft.npc));
    theft.party.Leave(theft.party.Guest());
    theft.party.Until([&] { return theft.host.PendingCrimes.empty(); }, "the NPC's next update after the guest left");
    CHECK(theft.host.Alarms.empty());
    CHECK_FALSE(theft.host.PartyIsCriminalTo(theft.npc));
}

SCENARIO("A guest's seen theft is warned: the owner takes it back from the guest's game, no bounty", "[crime][theft-warning]")
{
    // guest-theft-warned (2026-11-13): StartStealWarning (37556) and its step (procedure 40) name g_thePlayer; the
    // host's bridge puts the guest's copy in that place, and the given-back runs where the item's ownership is.
    Party party(2, SmokeWorld);
    auto& engine = Party::Engine(party.Host());
    auto& host = Crime(party.Host());
    auto& guest = Crime(party.Guest());
    host.SeenThefts = true;
    uint32_t owner = 0;
    party.As(party.Host(), [&] { owner = engine.LoadNpc(0x23ABE, 0x31D2E, {100.f, 0.f, 0.f}); });
    party.Agree("the owner and the players' copies exist everywhere");
    std::optional<uint32_t> guestSession;
    party.As(party.Guest(), [&] { guestSession = Utils::GetSessionIdByFormId(FakeEngine::kPlayer); });
    uint32_t thief{}, ownerSession{};
    party.As(party.Host(), [&] {
        thief = Utils::GetFormIdBySessionId(guestSession.value_or(0));
        ownerSession = Utils::GetSessionIdByFormId(owner).value_or(0);
    });
    REQUIRE(thief);
    REQUIRE(ownerSession);
    auto& guestEngine = Party::Engine(party.Guest());
    Inventory::Entry bottle; // stolen: owned by Orgnar (16059 stamps the owner on a theft)
    bottle.BaseId = GameId(0, 0x64B36);
    bottle.Count = 1;
    bottle.ExtraOwner = GameId(0, 0x1347B);
    bottle.Count = 2;
    Inventory::Entry note; // a quest object he owns: 16120 skips its list (0x14023B327)
    note.BaseId = GameId(0, 0x6F27B);
    note.Count = 1;
    note.ExtraOwner = bottle.ExtraOwner;
    note.IsQuestItem = true;
    party.As(party.Guest(), [&] { guestEngine.GetsItem(FakeEngine::kPlayer, bottle); });
    guestEngine.Actors.at(FakeEngine::kPlayer).Items.Entries.push_back(note); // the guest's mirror: the party's are not sent
    engine.Actors.at(FakeEngine::kPlayer).Items.Entries.push_back(note);      // the real one, the host's player's
    party.Until([&] { return engine.CountOf(thief, 0x64B36) == 2; }, "the host's copy of the thief carries the bottles");
    CrimeRequest theft;
    theft.Action = CrimeAction::Theft;
    theft.Item = GameId(0, 0x64B36);
    theft.Target = GameId(0, 0x33288);
    theft.Owner = GameId(0, 0x1347B);
    theft.Count = 1;
    theft.AllowWarning = true;
    guest.Actions.push_back(theft);
    party.Until([&] { return host.TheftWarnings == 1; }, "the guest's seen theft spends the party's warning");
    CHECK(host.CrimeIds == 0); // the warning returns before witnesses get the crime
    REQUIRE(host.Warnings.size() == 1);
    CHECK(host.Warnings.front().Thief == thief);
    CHECK(host.Gold.empty());
    party.As(party.Host(), [&] { host.EndWarnings(owner); });
    // guest-theft-warned (2026-11-29): the bottle left the guest and never reached the owner, whose copy's items are
    // the host's (items as their owner's part): the given-back is a put the host makes.
    party.Until([&] { return engine.CountOf(owner, 0x64B36) == 2 && guestEngine.CountOf(FakeEngine::kPlayer, 0x64B36) == 0; },
                "the owner holds the bottles on the host and the thief has none");
    CHECK(guestEngine.CountOf(FakeEngine::kPlayer, 0x6F27B) == 1);
    CHECK(engine.CountOf(owner, 0x6F27B) == 0);
    CHECK(engine.CountOf(FakeEngine::kPlayer, 0x6F27B) == 1);
    for (auto* pEngine : {&guestEngine, &engine})
        std::erase_if(pEngine->Actors.at(FakeEngine::kPlayer).Items.Entries, [](const auto& acEntry) { return acEntry.IsQuestItem; });
    party.Agree("the owner's items agree");
    CHECK(guest.Confiscated.empty()); // no engine call: the paid fine's alone
    CHECK(Crime(party.Guest(1)).Confiscated.empty());
    CHECK(host.Confiscated.empty());
    CHECK(guest.Gold.empty());
}

SCENARIO("A steal warning's given-back waits on the guest until the owner NPC is there", "[crime][theft-warning]")
{
    // CharacterService holds a spawn while the guest's reference is still loading: the notification can come first.
    constexpr uint32_t kOrgnar = 0x1A6D8, kOrgnarBase = 0x1A6D7, kSinkhole = 0x9C5E1;
    Party party(1, [](FakeEngine& aEngine) {
        SmokeWorld(aEngine);
        aEngine.PlaceNpc(kOrgnar, kOrgnarBase, kSinkhole, {-50.f, 20.f, 0.f});
    });
    auto& host = Party::Engine(party.Host());
    auto& guestEngine = Party::Engine(party.Guest());
    guestEngine.Actors.at(kOrgnar).Cell = 0x31D2E;
    guestEngine.Actors.at(kOrgnar).Initializing = true;
    party.As(party.Host(), [&] { host.NpcWalks(kOrgnar, 0x31D2E, {40.f, 10.f, 0.f}); });
    uint32_t session = 0;
    party.Until([&] {
        party.As(party.Host(), [&] { session = Utils::GetSessionIdByFormId(kOrgnar).value_or(0); });
        return session != 0;
    }, "the host names its NPC");
    for (int i = 0; i < 30; ++i)
        party.Frame();
    uint32_t here = 1;
    party.As(party.Guest(), [&] { here = Utils::GetFormIdBySessionId(session); });
    REQUIRE(here == 0); // the guest's spawn waits for its reference
    NotifyCrimeConfiscation due;
    due.Id = 1;
    due.Owner = GameId(0, 0x1347B);
    due.ToActor = session;
    Inventory::Entry bottle;
    bottle.BaseId = GameId(0, 0x64B36);
    bottle.Count = 1;
    bottle.ExtraOwner = due.Owner;
    party.As(party.Guest(), [&] { guestEngine.GetsItem(FakeEngine::kPlayer, bottle); });
    party.Until([&] { return host.CountOf(PlayerCopy(host), 0x64B36) == 1; }, "the host's copy of the guest carries it");
    party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(due); });
    for (int i = 0; i < 10; ++i)
        party.Frame();
    CHECK(guestEngine.CountOf(FakeEngine::kPlayer, 0x64B36) == 1);
    party.As(party.Guest(), [&] { guestEngine.FinishLoading(kOrgnar); });
    party.Until([&] { return host.CountOf(kOrgnar, 0x64B36) == 1 && guestEngine.CountOf(FakeEngine::kPlayer, 0x64B36) == 0; },
                "the given-back runs once the owner's copy is there");
}

SCENARIO("A reconnecting guest replaces stale bounty and receives its own lock decision", "[crime]")
{
    Party party(2);
    auto& host = Crime(party.Host());
    auto& guest = Crime(party.Guest());
    party.As(party.Guest(), [&] { party.Guest().GetTransport().Close(); });
    host.Gold = {{GameId(0, 0x28170), 55, 11, 0, 0, true}};
    guest.Gold = {{GameId(0, 0x28170), 1, 2}};
    party.Join(party.Guest());
    party.Until([&] { return guest.Gold == host.Gold; }, "the rejoining game receives authoritative bounty");
    host.JudgeAction = [](uint32_t, const CrimeRequest&) { return true; };
    CrimeRequest lock;
    lock.Action = CrimeAction::Lockpick;
    lock.Target = GameId(0, 0x1234);
    lock.Count = 81;
    guest.Actions.push_back(lock);
    party.Until([&] { return guest.Caught == 81; }, "the lockpicker receives the host witness decision");
    CHECK(Crime(party.Guest(1)).Caught == 0);
}

SCENARIO("Confiscation runs once on the chooser's game with its own stolen-item ownership", "[crime]")
{
    Party party(2, [](FakeEngine& aEngine) {
        aEngine.Actors.at(FakeEngine::kPlayer).Cell = 0x31D2E;
        aEngine.LoadCell(0x31D2E);
    });
    party.Agree("the payer's copy exists on the host");
    auto& engine = Party::Engine(party.Host());
    auto& host = Crime(party.Host());
    uint32_t payer{};
    for (const auto& [id, actor] : engine.Actors)
        if (actor.Player && actor.Copy) { payer = id; break; }
    REQUIRE(payer);
    host.Confiscations.push_back({.Actor = payer, .Faction = GameId(0, 0x28170)});
    party.Until([&] { return Crime(party.Guest()).Confiscated.size() + Crime(party.Guest(1)).Confiscated.size() == 1; },
                "only the payer's game confiscates its stolen stacks");
    CHECK(host.Confiscated.empty());
    party.As(party.Host(), [&] { CHECK(host.TakeConfiscations().empty()); });
    auto& chooser = Crime(party.Guest()).Confiscated.empty() ? party.Guest(1) : party.Guest();
    NotifyCrimeConfiscation replay;
    replay.Id = 1;
    replay.Faction = GameId(0, 0x28170);
    party.As(chooser, [&] {
        chooser.GetDispatcher().trigger(replay);
        chooser.GetDispatcher().trigger(replay);
    });
    CHECK(Crime(chooser).Confiscated.size() == 1);
}

SCENARIO("Criminal flags reach the whole party and the host maintains only player-copy crime state", "[crime]")
{
    Party party(2, [](FakeEngine& aEngine) {
        aEngine.Actors.at(FakeEngine::kPlayer).Cell = 0x31D2E;
        aEngine.LoadCell(0x31D2E);
    });
    party.Agree("the party's copies exist");
    auto& host = Crime(party.Host());
    host.Gold = {{GameId(0, 0x267EA), 0, 0, 0, 0, true}};
    party.Until([&] { return Crime(party.Guest()).Gold == host.Gold && Crime(party.Guest(1)).Gold == host.Gold; },
                "native criminal flags are shared even without a monetary bounty");
    REQUIRE(host.CrimePlayers.size() == 2);
    for (auto id : host.CrimePlayers)
    {
        const auto& actor = Party::Engine(party.Host()).Actors.at(id);
        CHECK(actor.Copy);
        CHECK(actor.Player);
    }
    CHECK(Crime(party.Guest()).CrimePlayers.empty());
    CHECK(Crime(party.Guest(1)).CrimePlayers.empty());
    Crime(party.Guest()).Gold.front().PlayerEnemy = false;
    party.Until([&] { return Crime(party.Guest()).Gold == host.Gold; }, "a local guest cannot clear party hostility");
    host.Gold.front().PlayerEnemy = false;
    party.Until([&] { return Crime(party.Guest()).Gold == host.Gold && Crime(party.Guest(1)).Gold == host.Gold; },
                "a host pardon clears the same flag in both guest games");
}

SCENARIO("A guard's arrest greeting reaches both guests and their jail choice tethers the party", "[crime][dialogue]")
{
    constexpr uint32_t smoke = 0x31D2E, jail = 0x30EF9, guardBase = 0x267EE, greeting = 0x2A37C;
    const IDialogueBridge::Option submit{.Topic = 0x267DD, .Info = 0xAD7C7, .Text = "I submit. Take me to jail."};
    Party party(2, [](FakeEngine& aEngine) {
        aEngine.Actors.at(FakeEngine::kPlayer).Cell = smoke;
        aEngine.LoadCell(smoke);
    });
    auto& host = Party::Engine(party.Host());
    auto& hostTalk = party.Host().ctx().at<FakeDialogue&>();
    hostTalk.Greeting = {submit};
    hostTalk.GreetingInfo = greeting;
    uint32_t guard{};
    party.As(party.Host(), [&] { guard = host.LoadNpc(guardBase, smoke); });
    party.Until([&] { return !Party::Engine(party.Guest()).CopiesOf(guardBase).empty()
                         && !Party::Engine(party.Guest(1)).CopiesOf(guardBase).empty(); }, "both guests have the guard");
    for (size_t i = 0; i < 2; ++i)
        party.Guest(i).ctx().at<FakeDialogue&>().RequiresGreeting = true;
    uint32_t sentences{};
    hostTalk.OnSaid = [&](const auto&) {
        ++sentences;
        host.PlayerTravels(jail, {50.f, 60.f, 70.f}); // native GoToPrison's arrival, not another crime transport
    };
    party.As(party.Host(), [&] { hostTalk.NpcGreets(guard); });
    party.Until([&] {
        for (size_t i = 0; i < 2; ++i)
        {
            const auto& talk = party.Guest(i).ctx().at<FakeDialogue&>();
            if (!talk.MenuOpen || talk.Options != std::vector{submit})
                return false;
        }
        return true;
    }, "every guest opens the native arrest greeting with the host's choices");
    for (size_t i = 0; i < 2; ++i)
        CHECK(party.Guest(i).ctx().at<FakeDialogue&>().StartedGreeting == greeting);
    const IDialogueBridge::Option fine{.Topic = 0x267DB, .Info = 0x267E0, .Text = "Pay the bounty. (50 gold)"};
    const std::vector choices{fine, submit};
    party.As(party.Host(), [&] { hostTalk.RebuildOptions(choices); });
    party.Until([&] {
        return party.Guest().ctx().at<FakeDialogue&>().Options == choices
            && party.Guest(1).ctx().at<FakeDialogue&>().Options == choices;
    }, "a native arrest-list rebuild reaches both guests before anyone picks");
    party.As(party.Guest(), [&] { party.Guest().ctx().at<FakeDialogue&>().PlayerPicks(1); });
    party.Until([&] {
        for (auto* game : {&party.Host(), &party.Guest(), &party.Guest(1)})
            if (Party::Engine(*game).Actors.at(FakeEngine::kPlayer).Cell != jail)
                return false;
        return true;
    }, "one jail sentence brings the host and both guests into the same cell");
    CHECK(sentences == 1);
    CHECK(hostTalk.Said == std::vector{submit});
    for (size_t i = 0; i < 2; ++i)
    {
        CHECK(party.Guest(i).ctx().at<FakeDialogue&>().Said.empty());
        const auto& player = Party::Engine(party.Guest(i)).Actors.at(FakeEngine::kPlayer);
        CHECK(player.Position[0] == 50.f);
        CHECK(player.Position[1] == 60.f);
        CHECK(player.Position[2] == 70.f);
    }
    party.Agree("the three games agree on the jailed party");
}

namespace
{
// A guest picks up its twin of a dagger the host's game made, owned by an NPC the host's game loaded in aOwnerCell:
// the theft the host judges, and the owner its StealAlarm gets.
struct CreatedTheft
{
    uint32_t Owner = 0;  // the owner NPC, the host's
    uint32_t Target = 0; // the theft's target, the host's
    CrimeRequest Request;
    std::vector<FakeCrime::Alarm> Stolen;
};

CreatedTheft StealCreated(uint32_t aOwnerCell)
{
    constexpr uint32_t kSmoke = 0x00031D2E;
    constexpr uint32_t kIronDagger = 0x0001397E;
    constexpr uint32_t kOwnerBase = 0x00013479;
    Party party(1, [aOwnerCell](FakeEngine& aEngine) {
        aEngine.Actors.at(FakeEngine::kPlayer).Cell = kSmoke;
        aEngine.LoadCell(kSmoke);
        aEngine.LoadCell(aOwnerCell);
    });
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    CreatedTheft theft;
    party.As(party.Host(), [&] { theft.Owner = host.LoadNpc(kOwnerBase, aOwnerCell); });
    party.Until([&] { return PlayerCopies(host).size() == 1 && !guest.CopiesOf(kOwnerBase).empty(); },
                "each game has the other's player, the guest the owner's copy");

    Inventory::Entry dagger;
    dagger.BaseId = SessionIdOf(kIronDagger);
    dagger.Count = 1;
    party.As(party.Host(), [&] { host.GetsItem(FakeEngine::kPlayer, dagger); });
    uint32_t made = 0;
    party.As(party.Host(), [&] { made = host.DropsInWorld(dagger); });
    party.Until([&] { return guest.Loose.size() == 1; }, "the guest's world has its twin");
    host.Loose.at(made).Owner = kOwnerBase;
    guest.Loose.begin()->second.Owner = kOwnerBase;

    party.As(party.Guest(), [&] { guest.PicksUp(guest.Loose.begin()->first); });
    auto& judge = Crime(party.Host());
    party.Until([&] { return judge.Judged.size() == 1; }, "the host judges the guest's theft");
    theft.Request = judge.Judged[0].second;
    party.As(party.Host(), [&] { theft.Target = Utils::GetFormIdBySessionId(theft.Request.TargetActor); });
    theft.Stolen = judge.Stolen;
    return theft;
}
} // namespace

SCENARIO("A guest steals an item the host's game made: the host judges it against its owner", "[crime][loose]")
{
    const auto cTheft = StealCreated(0x00031D2E);
    THEN("it names the owner, its NPC here, and the alarm gets the item's owner")
    {
        CHECK(cTheft.Target == cTheft.Owner);
        REQUIRE(cTheft.Stolen.size() == 1);
        CHECK(cTheft.Stolen[0].Owner == SessionIdOf(0x00013479));
    }
}

SCENARIO("A guest steals a made item whose owner stands a cell over: still judged", "[crime][loose]")
{
    const auto cTheft = StealCreated(0x00031D2F);
    THEN("the owner is named from the loaded actors, any cell (41382), and the alarm runs")
    {
        CHECK(cTheft.Target == cTheft.Owner);
        CHECK(cTheft.Stolen.size() == 1);
    }
}

namespace
{
// A guest sneaks up to a host NPC's copy and takes a sword from its pockets, caught or not.
struct Pickpocket
{
    static constexpr uint32_t kCell = 0x00031D2E, kNpcBase = 0x0001A67C, kSword = 0x00012EB7;
    Party party{1, [](FakeEngine& aEngine) {
                    aEngine.Actors.at(FakeEngine::kPlayer).Cell = kCell;
                    aEngine.LoadCell(kCell);
                }};
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    uint32_t npc = 0;

    Pickpocket()
    {
        party.As(party.Host(), [&] {
            npc = host.LoadNpc(kNpcBase, kCell, {30.f, 40.f, 0.f});
            host.GetsItem(npc, kSword, 2);
        });
        party.Until([&] { return guest.CopiesOf(kNpcBase).size() == 1 && guest.CountOf(Copy(), kSword) == 2; },
                    "the guest's copy of the NPC carries its two swords");
    }
    uint32_t Copy() const { return guest.CopiesOf(kNpcBase).empty() ? 0 : guest.CopiesOf(kNpcBase)[0]; }
    void Try(bool aCaught)
    {
        party.As(party.Guest(), [&] { guest.Pickpockets(Copy(), kSword, aCaught); });
    }
};
} // namespace

SCENARIO("A guest caught pickpocketing an NPC copy raises the host's alarm on the NPC", "[crime][pickpocket]")
{
    Pickpocket pick;
    pick.Try(true);
    auto& judge = Crime(pick.party.Host());
    pick.party.Until([&] { return !judge.Pickpocketed.empty(); }, "the host's game raises the caught pickpocket's alarm");
    CHECK(judge.Pickpocketed == std::vector{pick.npc});
    CHECK(judge.Judged.size() == 1);
    CHECK(pick.host.CountOf(pick.npc, Pickpocket::kSword) == 2);
    CHECK(pick.guest.CountOf(FakeEngine::kPlayer, Pickpocket::kSword) == 0);
}

SCENARIO("A guest's pickpocket of an NPC copy takes the item once", "[crime][pickpocket][container-transfer]")
{
    Pickpocket pick;
    pick.Try(false);
    pick.party.Until(
        [&] {
            return pick.guest.CountOf(FakeEngine::kPlayer, Pickpocket::kSword) == 1 &&
                   pick.host.CountOf(pick.npc, Pickpocket::kSword) == 1 &&
                   pick.guest.CountOf(pick.Copy(), Pickpocket::kSword) == 1;
        },
        "the guest carries one sword, the NPC and its copy one");
    pick.party.Agree("the NPC and player inventories agree");
    CHECK(Crime(pick.party.Host()).Judged.empty());
}

SCENARIO("A guest's pickpocket of a leveled NPC is the leveled form's on the guest's game", "[crime][pickpocket][container-transfer]")
{
    // Skyrim: a leveled actor's NPC is a temporary form each game makes, but a theft names the leveled character it
    // was placed from (ExtraLeveledCreature's original base, 11810), a form every game has.
    constexpr uint32_t kLeveled = 0x3DF17; // LvlBanditBoss
    Pickpocket pick;
    pick.party.As(pick.party.Host(), [&] {
        pick.host.Actors.at(pick.npc).LeveledBase = kLeveled;
        pick.host.Actors.at(pick.npc).Base = 0xFF000801;
    });
    pick.Try(false);
    pick.party.Until([&] { return pick.guest.CountOf(FakeEngine::kPlayer, Pickpocket::kSword) == 1; }, "the guest takes a sword");
    const auto cStacks = pick.guest.EntriesOf(FakeEngine::kPlayer, Pickpocket::kSword);
    REQUIRE(cStacks.size() == 1);
    CHECK(cStacks.front().ExtraOwner == GameId(0, kLeveled));
}
