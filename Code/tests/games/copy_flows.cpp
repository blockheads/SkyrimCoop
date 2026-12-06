// Copies across games (docs/design/copy-contract.md): an NPC the host's game loads gets a copy on each guest's game;
// a guest's player gets a copy on the host's; each goes, or follows, when its owner's actor does. Each ends with the
// actor checksum (Party::Agree).
#include "Party.h"
#include "Fixtures.h"

#include <core/FormIdComponent.h>
#include <core/LocalComponent.h>
#include <characters/ActorHeadUpdateEvent.h>
#include <characters/FaceGenComponent.h>
#include <characters/HeldCopyComponent.h>
#include <dialogue/DialogueEvent.h>
#include <core/PlayerLooksChangeEvent.h>
#include <Messages/PlayerLevelRequest.h>

#include <ranges>
#include <thread>

namespace
{
constexpr uint32_t kSmoke = 0x00031D2E;    // the cell everyone stands in
constexpr uint32_t kSinkhole = 0x0009C5E1; // another interior
constexpr uint32_t kGuard = 0x0001A67C;    // an NPC's base (a guard)
constexpr uint32_t kVilkas = 0x0001A695;   // an NPC placed in kSmoke (the same reference in every game)
constexpr uint32_t kVilkasBase = 0x0001A694;
constexpr uint32_t kAela = 0x0001A697; // an NPC placed in kSinkhole
constexpr uint32_t kAelaBase = 0x0001A696;
constexpr uint32_t kWatchman = 0x000D8C56;      // a guard placed in kSmoke on a leveled base (each game's own temporary NPC)
constexpr uint32_t kWatchmanBase = 0xFF000F00;

// That game simulates the actor and owns it in the session (CharacterService's LocalComponent).
bool OwnsHere(World& aGame, uint32_t aFormId)
{
    for (const auto cEntity : aGame.view<FormIdComponent, LocalComponent>())
        if (aGame.get<FormIdComponent>(cEntity).Id == aFormId)
            return true;
    return false;
}

// That game holds its reference as a copy of a host NPC that went (CharacterService::FollowOwner).
bool HeldHere(World& aGame, uint32_t aFormId)
{
    for (const auto cEntity : aGame.view<FormIdComponent, HeldCopyComponent>())
        if (aGame.get<FormIdComponent>(cEntity).Id == aFormId)
            return true;
    return false;
}

constexpr uint32_t kNordVampireRace = 0x00088794;
constexpr uint32_t kKhajiitRace = 0x00013745;
constexpr uint32_t kBretonRace = 0x00013741;

// That game's copy of the other game's player (a party of two), 0 while it has none.


// The copies that game made, ever (each respawn makes a new one).
size_t CopiesMade(const FakeEngine& acEngine)
{
    return std::ranges::fold_left(acEngine.Spawned | std::views::values, size_t{0}, std::plus{});
}

// That game's copy of acOwner's player wears its looks: its base's save data, weight, and the tints FaceGenSystem
// paints on its head.
bool WearsLooks(World& aGame, const FakeEngine& acOwner)
{
    const FakeEngine& cEngine = Party::Engine(aGame);
    const uint32_t cCopy = PlayerCopy(cEngine);
    if (!cCopy)
        return false;
    const auto& cBase = cEngine.Npcs.at(cEngine.GetActorBaseFormId(cCopy));
    const FaceGenComponent* cpFace = nullptr;
    for (const auto cEntity : aGame.view<FormIdComponent, FaceGenComponent>())
        if (aGame.get<FormIdComponent>(cEntity).Id == cCopy)
            cpFace = &aGame.get<FaceGenComponent>(cEntity);
    return cBase.Looks == acOwner.Player.Base && cBase.Weight == acOwner.Player.Weight && cpFace &&
           cpFace->FaceTints == acOwner.Player.FaceTints && cEngine.IsActorFacePainted(cCopy) &&
           cEngine.Actors.at(cCopy).HeadTints == acOwner.Player.FaceTints;
}

// A player's tints as the race menu leaves them: skin tone and a war paint.
Tints PaintedTints(uint32_t aPaint)
{
    Tints tints;
    tints.Entries.push_back({"Actors\\Character\\Character Assets\\TintMasks\\SkinTone.dds", 1.f, 0xC09070, 6});
    tints.Entries.push_back({"Actors\\Character\\Character Assets\\TintMasks\\FemaleHeadWarPaint_04.dds", 0.8f, aPaint, 3});
    return tints;
}

// The times a game's player's looks changed for its copies (PlayerService's PlayerLooksChangeEvent).
struct LooksChanges
{
    explicit LooksChanges(World& aGame)
        : Connection(aGame.GetDispatcher().sink<PlayerLooksChangeEvent>().connect<&LooksChanges::On>(*this))
    {
    }
    void On(const PlayerLooksChangeEvent&) { ++Count; }
    size_t Count = 0;
    entt::scoped_connection Connection;
};

// Each player in a look of their own: a Nord with a war paint, at Skyrim.esm's player's build.
void PaintedPlayers(FakeEngine& aEngine)
{
    SmokeWorld(aEngine);
    aEngine.Player.Base = "race 13746";
    aEngine.Player.FaceTints = PaintedTints(0x202020);
    aEngine.Player.Weight = 100.f;
}

// Each player at Skyrim.esm's player's build (weight 100), past a new NPC's 50.
void HeavyPlayers(FakeEngine& aEngine)
{
    SmokeWorld(aEngine);
    aEngine.Player.Weight = 100.f;
}

// The plugins' placed NPCs too: Vilkas in QASmoke, Aela in the sinkhole.
void PlacedNpcs(FakeEngine& aEngine)
{
    SmokeWorld(aEngine);
    aEngine.PlaceNpc(kVilkas, kVilkasBase, kSmoke, {100.f, 0.f, 0.f});
    aEngine.PlaceNpc(kAela, kAelaBase, kSinkhole, {-50.f, 20.f, 0.f});
    aEngine.PlaceNpc(kWatchman, kWatchmanBase, kSmoke, {60.f, -40.f, 0.f});
}
} // namespace

SCENARIO("An NPC the host's game loads gets a copy on the guest's game", "[copies]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());

    uint32_t npc = 0;
    party.As(party.Host(), [&] { npc = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return !guest.CopiesOf(kGuard).empty(); }, "the guest's game makes a copy of the host's guard");
    THEN("one copy, in the cell, alive, and the host's guard is no copy")
    {
        CHECK(guest.CopiesOf(kGuard).size() == 1);
        CHECK(guest.Actors.at(guest.CopiesOf(kGuard)[0]).Cell == kSmoke);
        CHECK(!host.Actors.at(npc).Copy);
        party.Agree("the games agree on the guard");
    }

    WHEN("the host's guard goes (its cell unloads it) the frame the guest got its copy")
    {
        // The host's game owns it from its announcement: no frame waits for an answer.
        REQUIRE(OwnsHere(party.Host(), npc));
        party.As(party.Host(), [&] { host.Actors.erase(npc); });
        party.Until([&] { return guest.CopiesOf(kGuard).empty(); }, "the guest's copy goes");
        party.Agree("the games agree on the actors left");
    }

    WHEN("the host's guard goes once the host's game owns it")
    {
        party.Until([&] { return OwnsHere(party.Host(), npc); }, "the host's game owns its guard");
        party.As(party.Host(), [&] { host.Actors.erase(npc); });
        party.Until([&] { return guest.CopiesOf(kGuard).empty(); }, "the guest's copy goes");
        party.Agree("the games agree on the actors left");
    }
}

SCENARIO("A guest's player gets a copy on the host's game", "[copies]")
{
    Party party(1, HeavyPlayers);
    FakeEngine& host = Party::Engine(party.Host());

    const auto cPlayerCopies = [&] {
        size_t copies = 0;
        for (const uint32_t cId : host.CopiesOf())
            copies += host.Actors.at(cId).Player;
        return copies;
    };
    party.Until([&] { return cPlayerCopies() == 1; }, "the host's game makes a copy of the guest's player");
    party.Agree("each game has the other's player");
    THEN("each player's copy has its player's build (its weight, which the base's save data leaves out)")
    {
        FakeEngine& guest = Party::Engine(party.Guest());
        for (FakeEngine* pGame : {&host, &guest})
            for (const uint32_t cId : pGame->CopiesOf())
                if (pGame->Actors.at(cId).Player)
                    CHECK(pGame->GetActorBaseWeight(cId) == 100.f);
    }

    WHEN("the guest leaves")
    {
        party.Leave(party.Guest());
        party.Until([&] { return cPlayerCopies() == 0; }, "the host's copy of the guest's player goes");
    }
}

SCENARIO("A copy holding the do-nothing package can be asked its procedure, as a copy and after", "[copies][copy-package]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Host(), [&] { host.LoadNpc(0xA2C8E, 0x31D2E, {}); });
    party.Until([&] { return guest.CopiesOf(0xA2C8E).size() == 1; }, "the copy appears");
    const uint32_t cCopy = guest.CopiesOf(0xA2C8E).front();

    // Its owner's package is one the engine made: no id both games share, so it holds its own do-nothing.
    guest.SetCopyAiFields(cCopy, {});
    // Skyrim: a condition asks a live copy GetCurrentAIProcedure; a released one checks for a new package when it next loads.
    CHECK(guest.ReadsProcedure(cCopy));
    guest.SetActorCopy(cCopy, false);
    CHECK(guest.ReadsProcedure(cCopy));
    // Released, the NPC is this game's own: a do-nothing package nothing ends would leave it standing frozen.
    CHECK(guest.Actors.at(cCopy).RunningPackageType != 27);
}

SCENARIO("A player's looks change on the existing copies", "[copies][copy-looks]")
{
    Party party(1, PaintedPlayers);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return WearsLooks(party.Host(), guest) && WearsLooks(party.Guest(), host); },
                "each game's copy of the other's player wears its looks");
    party.Agree("each game has the other's player");
    const uint32_t cHostCopy = PlayerCopy(host);
    const uint32_t cGuestCopy = PlayerCopy(guest);

    WHEN("the guest's player catches vampirism: its race switches, its skin with it")
    {
        host.SetAnimationGraphDescriptorHash(cHostCopy, 0x1234);
        party.As(party.Guest(), [&] {
            guest.Player.FaceTints = PaintedTints(0x101010);
            guest.PlayerSwitchesRace(kNordVampireRace);
        });
        party.Until([&] { return WearsLooks(party.Host(), guest); }, "the host's existing copy wears the vampire skin");
        party.Agree("the games agree on the guest's player");
        CHECK(host.GetAnimationGraphDescriptorHash(cHostCopy) == 0);
    }

    WHEN("the guest's player turns werewolf and back: its change script adds the howl after the race switch and takes it after the switch back")
    {
        constexpr uint32_t cWerewolfRace = 0xCDD84, cHowlOfTerror = 0xCF790;
        // The script's AddShout and RemoveShout run frames after the switch's TESSwitchRaceCompleteEvent.
        for (const auto& [cRace, cKnows] : {std::pair{cWerewolfRace, true}, std::pair{kBretonRace, false}})
        {
            party.As(party.Guest(), [&] { guest.PlayerSwitchesRace(cRace); });
            party.Until([&] { return WearsLooks(party.Host(), guest); }, "the host's copy takes the race");
            party.As(party.Guest(), [&] { guest.PlayerShout(cHowlOfTerror, cKnows); });
            party.Until([&] { return WearsLooks(party.Host(), guest); }, "the host's copy's base holds the guest's shouts");
        }
        party.Agree("the games agree on the guest's player");
    }

    WHEN("the guest's player tries races in the race menu, then a new build and war paint, and closes it")
    {
        const size_t cMade = CopiesMade(host);
        const LooksChanges cChanges(party.Guest());
        party.As(party.Guest(), [&] {
            guest.PlayerUsesRaceMenu([&] {
                guest.PlayerSwitchesRace(kKhajiitRace);
                guest.PlayerSwitchesRace(kBretonRace);
                guest.Player.Weight = 0.f;
                guest.Player.FaceTints = PaintedTints(0x8000FF);
            });
        });
        party.Until([&] { return WearsLooks(party.Host(), guest); }, "the host's copy wears what the menu made");
        party.Agree("the games agree on the guest's player");
        THEN("the existing copy changes once, when the menu closes")
        {
            CHECK(cChanges.Count == 1);
            CHECK(CopiesMade(host) == cMade);
        }
    }

    WHEN("a same-race barber change waits for a save to finish, then removes the old tints")
    {
        host.BlockAppearance = true;
        const std::string cBefore = host.Npcs.at(host.GetActorBaseFormId(cHostCopy)).Looks;
        party.As(party.Guest(), [&] {
            guest.PlayerUsesRaceMenu([&] {
                guest.Player.Base = "barber's new face";
                guest.Player.FaceTints = {};
                guest.Player.Weight = 25.f;
            });
        });
        party.Until([&] { return host.AppearanceAttempts > 0; }, "the look update waits for the save");
        CHECK(host.Npcs.at(host.GetActorBaseFormId(cHostCopy)).Looks == cBefore);
        host.BlockAppearance = false;
        party.Until([&] { return host.Npcs.at(host.GetActorBaseFormId(cHostCopy)).Looks == guest.Player.Base; },
                    "the existing copy takes the barber's looks after the save");
        CHECK(host.Npcs.at(host.GetActorBaseFormId(cHostCopy)).Weight == 25.f);
        for (auto&& [cEntity, form] : party.Host().view<FormIdComponent>().each())
            if (form.Id == cHostCopy)
                CHECK_FALSE(party.Host().all_of<FaceGenComponent>(cEntity));
    }

    WHEN("the host's player switches race")
    {
        party.As(party.Host(), [&] {
            host.ForceActorValue(FakeEngine::kPlayer, 0, FakeEngine::kHealth, 175.f);
            host.ForceActorValue(FakeEngine::kPlayer, 2, FakeEngine::kHealth, 145.f);
            host.ForceActorValue(FakeEngine::kPlayer, 0, 17, 65.f); // Speech learned since the first spawn
            host.ForceActorValue(FakeEngine::kPlayer, 2, 17, 65.f);
        });
        party.Until([&] { return guest.GetActorValue(cGuestCopy, FakeEngine::kHealth) == 145.f &&
                                guest.GetActorPermanentValue(cGuestCopy, FakeEngine::kHealth) == 175.f &&
                                guest.GetActorValue(cGuestCopy, 17) == 65.f; },
                    "the guest sees the host's values before switching race");
        party.As(party.Host(), [&] { host.PlayerSwitchesRace(kKhajiitRace); });
        party.Until([&] { return WearsLooks(party.Guest(), host); }, "the guest's existing copy wears the Khajiit looks");
        party.Agree("the games agree on the host's player");
        CHECK(guest.GetActorPermanentValue(cGuestCopy, FakeEngine::kHealth) == 175.f);
        CHECK(guest.GetActorValue(cGuestCopy, FakeEngine::kHealth) == 145.f);
        CHECK(guest.GetActorValue(cGuestCopy, 17) == 65.f);
    }
    CHECK(PlayerCopy(host) == cHostCopy);
    CHECK(PlayerCopy(guest) == cGuestCopy);

}

SCENARIO("A head the loader thread attaches during a cog swap waits for the next World", "[copies][copy-looks][cog-swap]")
{
    // Seen 2026-12-01 and 12-03: the guest crashed reading 0x388 (World::Runner() with no World) in the head hook.
    Party party(1, PaintedPlayers);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return WearsLooks(party.Guest(), host); }, "the guest's copy of the host's player wears its paint");
    const uint32_t cCopy = PlayerCopy(guest);
    party.As(party.Guest(), [&] { guest.Unload3D(cCopy); });
    party.Step(party.Guest());

    WHEN("its QueuedCharacter sets up the copy's worn items and head on the loader thread while no World is there")
    {
        // The swap's windows: the old DLL's World gone before its hooks (PluginUnload), the new DLL's hooks before its World.
        SetCurrentWorld(nullptr);
        std::thread([&] {
            guest.Actors.at(cCopy).Loaded = true;
            guest.AttachHead(cCopy);
        }).join();
        party.Step(party.Guest());
        CHECK_FALSE(guest.IsActorFacePainted(cCopy));
        party.As(party.Guest(), [&] { guest.Unload3D(cCopy); });
        party.Step(party.Guest());
        guest.Actors.at(cCopy).Loaded = true;
        party.Until([&] { return WearsLooks(party.Guest(), host); }, "the copy's next head is painted");
    }
}

SCENARIO("A World destroyed as the current one takes no more events from other threads", "[copies][cog-swap]")
{
    {
        World world(MakeFakeEngine());
        SetCurrentWorld(&world);
        CHECK(World::Post(ActorHeadUpdateEvent{0x14}));
    }
    std::thread([] {
        CHECK_FALSE(World::Post(ActorHeadUpdateEvent{0x14}));
        CHECK_FALSE(World::Queue([] {}));
    }).join();
}

SCENARIO("A player's copy keeps its painted face when its 3D is built again", "[copies][copy-looks]")
{
    // Seen 2026-11-08: black faces after a new area; the new head has its base's FaceTint file, which a copy's has not.
    Party party(1, PaintedPlayers);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return WearsLooks(party.Guest(), host); }, "the guest's copy of the host's player wears its paint");
    const uint32_t cCopy = PlayerCopy(guest);

    WHEN("the copy's 3D unloads and loads again where it stands")
    {
        party.As(party.Guest(), [&] { guest.Unload3D(cCopy); });
        party.Step(party.Guest());
        guest.Actors.at(cCopy).Loaded = true;
        party.Until([&] { return WearsLooks(party.Guest(), host); }, "the rebuilt head wears the host's paint again");
    }

    WHEN("the party travels to a new area")
    {
        party.As(party.Host(), [&] { host.PlayerTravels(kSinkhole, {100.f, 200.f, 0.f}); });
        party.Until([&] { return guest.Actors.at(FakeEngine::kPlayer).Cell == kSinkhole && guest.Actors.at(cCopy).Cell == kSinkhole; },
                    "the party arrives in the sinkhole");
        party.Until([&] { return WearsLooks(party.Guest(), host); }, "the copy's new head wears the host's paint");
    }
    CHECK(PlayerCopy(guest) == cCopy);
}

SCENARIO("The host's NPC goes away: its copy does what it does", "[copies]")
{
    Party party(1, PlacedNpcs);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());

    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {-30.f, 10.f, 0.f}); });
    party.Until([&] { return guest.IsActorCopy(kVilkas) && guest.CopiesOf(kGuard).size() == 1; },
                "the guest's Vilkas is the host's copy, and it has the host's guard");
    party.Agree("the games agree on Vilkas and the guard");

    WHEN("a quest moves the host's Vilkas to the sinkhole, which nobody has loaded")
    {
        party.As(party.Host(), [&] { host.MoveActorTo(kVilkas, kSinkhole, 300.f, 300.f, 0.f); });
        party.Until([&] { return guest.Actors.at(kVilkas).Cell == kSinkhole; },
                    "the guest's Vilkas follows to the sinkhole",
                    [&] { return std::format("the guest's Vilkas in {:X}", guest.Actors.at(kVilkas).Cell); });
        THEN("it is the guest's reference still, held as a copy")
        {
            CHECK(guest.IsActorCopy(kVilkas));
            CHECK(HeldHere(party.Guest(), kVilkas));
            party.Agree("the games agree on the moved Vilkas");
        }

        AND_WHEN("he comes back")
        {
            party.As(party.Host(), [&] { host.MoveActorTo(kVilkas, kSmoke, 120.f, 10.f, 0.f); });
            party.Until([&] { return OwnsHere(party.Host(), kVilkas) && !HeldHere(party.Guest(), kVilkas); },
                        "the host's game owns Vilkas again and the guest's copy is its copy again");
            party.Agree("the games agree on Vilkas back");
        }
    }

    WHEN("the host's Vilkas is disabled")
    {
        party.As(party.Host(), [&] { host.DisableActor(kVilkas, false); });
        party.Until([&] { return guest.IsActorDisabled(kVilkas); }, "the guest's Vilkas is disabled");
        THEN("still a copy") CHECK(guest.IsActorCopy(kVilkas));
        party.Agree("the games agree on the disabled Vilkas");
    }

    // A plugin's reference marked deleted on a guest was in both guest crashes loading the host's save
    // (docs/re/crashes/2026-10-30-deleted-placed-ref-load.md): the host's save carries the deletion.
    WHEN("the host deletes a placed NPC")
    {
        const uint32_t cPlaced = GENERATE(kVilkas, kWatchman);
        party.Until([&] { return guest.IsActorCopy(cPlaced); }, "the guest's reference is the host's copy");
        party.As(party.Host(), [&] { host.DisableActor(cPlaced, true); });
        party.Until([&] { return guest.IsActorDisabled(cPlaced); }, "the guest's reference goes with the host's");
        THEN("it is disabled, still a copy, and not deleted")
        {
            CHECK(guest.IsActorCopy(cPlaced));
            CHECK_FALSE(guest.IsActorDeleted(cPlaced));
        }
    }

    WHEN("the host's guard walks out of the loaded cells")
    {
        party.As(party.Host(), [&] { host.MoveActorTo(guard, kSinkhole, 0.f, 0.f, 0.f); });
        party.Until([&] { return guest.CopiesOf(kGuard).empty(); }, "the guest's copy of the guard is deleted");
        party.Agree("the games agree on the actors left");
    }
}

SCENARIO("The host's NPC speaks while the guest's copy has no 3D yet: the copy stays silent", "[copies]")
{
    Party party(1, PlacedNpcs);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {-30.f, 10.f, 0.f}); });
    party.Until([&] { return guest.IsActorCopy(kVilkas) && guest.CopiesOf(kGuard).size() == 1; },
                "the guest's Vilkas is the host's copy, and it has the host's guard");

    // The guest's game still loading him (2026-10-23, a bandit after a teleport): Actor::SpeakSound crashed it.
    guest.Actors.at(kVilkas).Loaded = false;
    party.As(party.Host(), [&] {
        party.Host().GetDispatcher().trigger(DialogueEvent(kVilkas, "vilkas.fuz"));
        party.Host().GetDispatcher().trigger(DialogueEvent(guard, "guard.fuz"));
    });
    party.Until([&] { return !guest.Lines.empty() && guest.Lines.back().second == "guard.fuz"; },
                "the guest's guard says the line said after Vilkas's");
    CHECK(guest.SpokeWithout3D == 0);
    CHECK(guest.Lines.size() == 1);
}

SCENARIO("A guest joins while the party is elsewhere: it is brought there and gets every copy", "[copies]")
{
    Party party(1, PlacedNpcs, false);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());

    // The host's game in the sinkhole with Aela and a guard there, the guard dead; the guest's game in QASmoke.
    party.As(party.Host(), [&] { host.PlayerTravels(kSinkhole, {10.f, 10.f, 0.f}); });
    uint32_t guard = 0;
    party.As(party.Host(), [&] {
        guard = host.LoadNpc(kGuard, kSinkhole, {40.f, -40.f, 0.f});
        host.Hit(guard, 200.f);
    });
    party.Until([&] { return OwnsHere(party.Host(), kAela) && OwnsHere(party.Host(), guard); },
                "the host's game owns Aela and the guard");
    REQUIRE(host.IsActorDead(guard));

    WHEN("the guest joins")
    {
        party.Join(party.Guest());
        party.Until([&] { return guest.GetPlayerParentCellId() == kSinkhole; }, "the guest is brought to the party",
                    [&] { return std::format("the guest's player in {:X}", guest.GetPlayerParentCellId()); });
        THEN("it has a copy of each of the host's actors, the guard dead")
        {
            party.Agree("the games agree on every actor");
            CHECK(guest.IsActorCopy(kAela));
            REQUIRE(guest.CopiesOf(kGuard).size() == 1);
            CHECK(guest.IsActorDead(guest.CopiesOf(kGuard)[0]));
        }
    }
}

namespace
{
constexpr uint32_t kTamriel = 0x0000003C;
constexpr uint32_t kFirstTamrielCell = 0x00020000; // the fake's: cells (-6..6, -6..6)
constexpr glm::vec3 kHostStands{100.f, 100.f, 0.f}; // in cell (0, 0)

void Outdoors(FakeEngine& aEngine)
{
    aEngine.Exterior(kTamriel, kFirstTamrielCell, 6);
    aEngine.PlayerStands(aEngine.CellAt(kTamriel, kHostStands), kHostStands);
}
} // namespace

SCENARIO("A guest joins outdoors four cells from the host, out of its grid: it is brought to the party", "[copies]")
{
    Party party(1, Outdoors, false);
    FakeEngine& guest = Party::Engine(party.Guest());

    const glm::vec3 cFar{4 * 4096.f + 100.f, 100.f, 0.f}; // in cell (4, 0)
    party.As(party.Guest(), [&] { guest.PlayerStands(guest.CellAt(kTamriel, cFar), cFar); });
    party.Join(party.Guest());

    const auto cFromHost = [&] {
        const auto& cPlayer = guest.Actors.at(FakeEngine::kPlayer);
        return glm::distance(glm::vec3{cPlayer.Position[0], cPlayer.Position[1], cPlayer.Position[2]}, kHostStands);
    };
    party.Until([&] { return cFromHost() < 64.f; }, "the guest is brought to the host's player",
                [&] { return std::format("the guest's player {} units from the host's", cFromHost()); });
    party.Agree("the games agree on the players");
}

namespace
{
// An exterior cell the engine made at load (no plugin has a record for it: a created form id), as the Throat of the
// World's summit on LateAfterDragonslayerBackinSkyrim, with the plugins' NPC standing in it.
constexpr uint32_t kMadeCell = 0xFF000A15;
constexpr glm::vec3 kInMadeCell{4096.f + 100.f, 100.f, 0.f}; // cell (1, 0), in the loaded grid

void OutdoorsByAMadeCell(FakeEngine& aEngine)
{
    aEngine.Exterior(kTamriel, kFirstTamrielCell, 6);
    aEngine.Exteriors.erase(aEngine.CellAt(kTamriel, kInMadeCell));
    aEngine.Exteriors[kMadeCell] = {kTamriel, 1, 0};
    aEngine.PlayerStands(aEngine.CellAt(kTamriel, kHostStands), kHostStands);
    aEngine.PlaceNpc(kVilkas, kVilkasBase, kMadeCell, kInMadeCell);
    aEngine.Actors.at(kVilkas).WorldSpace = kTamriel;
}
} // namespace

SCENARIO("The host's NPC in an exterior cell the engine made gets a copy on the guest", "[copies]")
{
    Party party(1, OutdoorsByAMadeCell);
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kVilkas); }, "the guest's Vilkas is a copy of the host's");
    CHECK(guest.Actors.at(kVilkas).Cell == kMadeCell);
    party.Agree("the games agree on Vilkas");
}

SCENARIO("A player's level follows its owner on the existing copy", "[copies][copy-level]")
{
    Party party(1, SmokeWorld);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopy(host) && PlayerCopy(guest); }, "both games have the other player's copy");
    for (auto* pOwner : {&party.Guest(), &party.Host()})
    {
        auto& shown = pOwner == &party.Guest() ? host : guest;
        const uint32_t cCopy = PlayerCopy(shown);
        for (uint16_t level : {13, 2})
        {
            party.As(*pOwner, [&] {
                PlayerLevelRequest request;
                request.NewLevel = level;
                REQUIRE(pOwner->GetTransport().Send(request));
            });
            party.Until([&] { return shown.Npcs.at(shown.GetActorBaseFormId(cCopy)).Level == level; },
                        "the existing copy's base follows level " + std::to_string(level));
            CHECK(PlayerCopy(shown) == cCopy);
        }
    }
}

namespace
{
constexpr uint32_t kOlava = 0x0001A699;
constexpr uint32_t kOlavaBase = 0x0001A698;
constexpr uint32_t kOlavaParent = 0x000F0001; // an enable parent, a marker in the fake
constexpr glm::vec3 kFarOutside{5 * 4096.f + 100.f, 100.f, 0.f}; // in cell (5, 0): nobody's loaded cells

void OutdoorsWithOlava(FakeEngine& aEngine)
{
    Outdoors(aEngine);
    aEngine.PlaceNpc(kOlava, kOlavaBase, aEngine.CellAt(kTamriel, kHostStands), {200.f, 100.f, 0.f});
}
} // namespace

// held-copy-goes-with-owner (Skyrim 2026-11-06): a persistent reference there has no parent cell. The host's events alone
// decide when a copy appears: hidden as its owner goes, nothing in the guest's game shows it again (copy-lifecycle.md).
SCENARIO("A quest moves the host's persistent NPC outdoors out of the loaded cells: the guest's follows, hidden", "[copies]")
{
    Party party(1, OutdoorsWithOlava);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Guest(), [&] { guest.Actors.at(kOlava).Persistent = true; });
    party.As(party.Host(), [&] { host.Actors.at(kOlava).Persistent = true; });
    party.Until([&] { return guest.IsActorCopy(kOlava); }, "the guest's Olava is the host's copy");

    party.As(party.Host(), [&] { host.MoveActorTo(kOlava, host.CellAt(kTamriel, kFarOutside), kFarOutside.x, kFarOutside.y, 0.f); });
    party.Until([&] { return HeldHere(party.Guest(), kOlava); }, "the guest holds its Olava with no owner",
                [&] { return std::format("the guest's Olava in cell {:X}", guest.Actors.at(kOlava).Cell); });
    THEN("she is where the host's is, hidden, still a copy")
    {
        CHECK(guest.Actors.at(kOlava).Position[0] == kFarOutside.x);
        CHECK(guest.IsActorCopy(kOlava));
        CHECK(guest.IsActorDisabled(kOlava));
        party.Agree("the games agree on Olava away");
    }
    AND_WHEN("the guest's loaded cells reach her, the host's not")
    {
        party.As(party.Guest(), [&] { guest.Attached.insert(guest.CellAt(kTamriel, kFarOutside)); });
        for (int i = 0; i < 10; ++i)
            party.Frame();
        THEN("her 3D does not load") CHECK_FALSE(guest.ActorHas3D(kOlava));
        party.Agree("the games agree with Olava hidden");
    }
    AND_WHEN("the guest's game enables her (a script, the host's enabled state for her cell)")
    {
        party.As(party.Guest(), [&] { guest.EnableActor(kOlava); });
        for (int i = 0; i < 10; ++i)
            party.Frame();
        THEN("she stays hidden") CHECK(guest.IsActorDisabled(kOlava));
    }
    AND_WHEN("her enable parent loads enabled on the guest (20271's raw flag)")
    {
        party.As(party.Guest(), [&] {
            guest.Actors.at(kOlava).EnableParent = kOlavaParent;
            guest.EnableParentLoads(kOlavaParent, false);
        });
        for (int i = 0; i < 10; ++i)
            party.Frame();
        THEN("she stays hidden") CHECK(guest.IsActorDisabled(kOlava));
    }
    AND_WHEN("the host's game has her near its player again")
    {
        party.As(party.Host(), [&] { host.MoveActorTo(kOlava, host.CellAt(kTamriel, kHostStands), 200.f, 100.f, 0.f); });
        party.Until([&] { return OwnsHere(party.Host(), kOlava) && guest.ActorHas3D(kOlava) && !HeldHere(party.Guest(), kOlava); },
                    "her spawn shows her as the host's copy");
        party.Agree("the games agree with Olava back");
    }
}

// A rabbit at the host's grid's edge; Olava read with nothing to follow (bugs-map.md, D).
SCENARIO("The host's game drops a placed NPC where the guest still has it: a copy with no owner goes", "[copies]")
{
    Party party(1, OutdoorsWithOlava);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kOlava) && guest.ActorHas3D(kOlava); }, "the guest shows the host's Olava");

    party.As(party.Host(), [&] { host.Actors.at(kOlava).Loaded = false; });
    party.Until([&] { return !guest.ActorHas3D(kOlava); }, "the guest's copy with no owner goes");
    THEN("she is hidden, a copy still")
    {
        CHECK(guest.IsActorDisabled(kOlava));
        CHECK(guest.IsActorCopy(kOlava));
        party.Agree("the games agree with Olava gone");
    }
    AND_WHEN("the host's game has her again")
    {
        party.As(party.Host(), [&] { host.Actors.at(kOlava).Loaded = true; });
        party.Until([&] { return OwnsHere(party.Host(), kOlava) && guest.ActorHas3D(kOlava) && !HeldHere(party.Guest(), kOlava); },
                    "she is back as the host's copy");
        party.Agree("the games agree with Olava back");
    }
    AND_WHEN("the session ends")
    {
        party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(DisconnectedEvent{}); });
        THEN("the guest's reference is its own and shown again") CHECK_FALSE(guest.IsActorDisabled(kOlava));
    }
}

// A placed guard's trip home (leveled-placed-npc-is-hosts, Skyrim 2026-11-06 and 2026-11-07): the engine frees a
// non-persistent reference out of the loaded cells, enabled (37501) or disabled (its cell's unload, 19113). Kept
// persistent while held, it is there for the host's next spawn.
SCENARIO("The guest's non-persistent reference follows the host's NPC out of the loaded cells: kept, hidden", "[copies]")
{
    Party party(1, OutdoorsWithOlava);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Guest(), [&] { guest.Actors.at(kOlava).Collectable = true; });
    party.Until([&] { return guest.IsActorCopy(kOlava); }, "the guest's guard is the host's copy");

    party.As(party.Host(), [&] { host.MoveActorTo(kOlava, host.CellAt(kTamriel, kFarOutside), kFarOutside.x, kFarOutside.y, 0.f); });
    party.Until([&] { return HeldHere(party.Guest(), kOlava); }, "the guest holds its guard with no owner");
    THEN("its reference is kept where the host's went, hidden")
    {
        REQUIRE(guest.Actors.contains(kOlava));
        CHECK(guest.Actors.at(kOlava).Position[0] == kFarOutside.x);
        CHECK(guest.IsActorDisabled(kOlava));
        party.Agree("the games agree with the guard away");
    }
    AND_WHEN("the session ends")
    {
        party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(DisconnectedEvent{}); });
        THEN("nobody holds it out of the loaded cells: the engine saves and frees it (15331)")
            CHECK_FALSE(guest.Actors.contains(kOlava));
    }
    AND_WHEN("the host's guard comes back")
    {
        party.As(party.Host(), [&] { host.MoveActorTo(kOlava, host.CellAt(kTamriel, kHostStands), 200.f, 100.f, 0.f); });
        party.Until([&] { return guest.IsActorCopy(kOlava) && guest.ActorHas3D(kOlava) && !HeldHere(party.Guest(), kOlava); },
                    "the guest's own reference is its copy again");
        party.Agree("the games agree with the guard back");
    }
}

// copy-unloads-with-stored-package (Skyrim 2026-12-05): a quest alias's let-go (DemoteReference 15331) of a held copy
// cleared the persistence we set by the flag alone (19597) and, its cell detached, saved it, took it out of its cell and
// freed its handle while the copy was still held. Held as one more owner (15330), the alias's let-go leaves it kept.
SCENARIO("A held copy a quest alias lets go stays kept for the session", "[copies]")
{
    constexpr uint32_t cQuest = 0x000D1CEA;
    Party party(1, OutdoorsWithOlava);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Guest(), [&] { guest.Actors.at(kOlava).Collectable = true; });
    party.Until([&] { return guest.IsActorCopy(kOlava); }, "the guest's guard is the host's copy");
    party.As(party.Guest(), [&] { guest.Promote(kOlava, cQuest); });

    party.As(party.Host(), [&] { host.MoveActorTo(kOlava, host.CellAt(kTamriel, kFarOutside), kFarOutside.x, kFarOutside.y, 0.f); });
    party.Until([&] { return HeldHere(party.Guest(), kOlava); }, "the guest holds its guard with no owner");
    party.As(party.Guest(), [&] { guest.Demote(kOlava, cQuest); });
    THEN("the alias's let-go leaves it held, persistent, where the host's went")
    {
        REQUIRE(guest.Actors.contains(kOlava));
        CHECK(guest.Actors.at(kOlava).Persistent);
        CHECK(HeldHere(party.Guest(), kOlava));
        CHECK(guest.UnloadSaveCrashes == 0);
        party.Agree("the games agree with the guard away");
    }
    AND_WHEN("the session ends")
    {
        party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(DisconnectedEvent{}); });
        THEN("nobody holds it out of the loaded cells: the engine saves and frees it") CHECK_FALSE(guest.Actors.contains(kOlava));
    }
}

SCENARIO("The session's end releases only a hold the guest took", "[copies]")
{
    Party party(1, OutdoorsWithOlava);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kOlava); }, "the guest's guard is the host's copy");
    GIVEN("a guard persistent in its plugin (19596)")
    {
        party.As(party.Guest(), [&] { guest.Actors.at(kOlava).OriginalPersistent = true; });
        party.As(party.Host(), [&] { host.MoveActorTo(kOlava, host.CellAt(kTamriel, kFarOutside), kFarOutside.x, kFarOutside.y, 0.f); });
        party.Until([&] { return HeldHere(party.Guest(), kOlava); }, "the guest holds its guard with no owner");
        party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(DisconnectedEvent{}); });
        THEN("our let-go leaves it where its plugin keeps it") CHECK(guest.Actors.contains(kOlava));
    }
    GIVEN("a guard the engine refuses to promote, persistent by another flag")
    {
        party.As(party.Guest(), [&] {
            guest.Actors.at(kOlava).Unpromotable = true;
            guest.Actors.at(kOlava).Persistent = true;
        });
        party.As(party.Host(), [&] { host.MoveActorTo(kOlava, host.CellAt(kTamriel, kFarOutside), kFarOutside.x, kFarOutside.y, 0.f); });
        party.Until([&] { return HeldHere(party.Guest(), kOlava); }, "the guest holds its guard with no owner");
        party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(DisconnectedEvent{}); });
        THEN("no hold was taken, so none is let go (12059 would clear a reference with no owners)")
        {
            REQUIRE(guest.Actors.contains(kOlava));
            CHECK(guest.Actors.at(kOlava).Persistent);
        }
    }
}

// A copy held as its owner's actor is disabled stays so: no enable shows it, nor the session's end.
SCENARIO("The host disables its placed NPC: the guest's copy refuses enables and stays disabled after the session", "[copies]")
{
    Party party(1, OutdoorsWithOlava);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kOlava) && guest.ActorHas3D(kOlava); }, "the guest shows the host's Olava");

    party.As(party.Host(), [&] { host.DisableActor(kOlava, false); });
    party.Until([&] { return HeldHere(party.Guest(), kOlava) && guest.IsActorDisabled(kOlava); }, "the guest's copy is disabled as the host's");
    party.As(party.Guest(), [&] {
        guest.EnableActor(kOlava);
        guest.Actors.at(kOlava).EnableParent = kOlavaParent;
        guest.EnableParentLoads(kOlavaParent, false);
    });
    for (int i = 0; i < 10; ++i)
        party.Frame();
    THEN("an enable or her enable parent's load does not show her") CHECK(guest.IsActorDisabled(kOlava));
    AND_WHEN("the session ends")
    {
        party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(DisconnectedEvent{}); });
        THEN("she stays disabled, as the host's save has her") CHECK(guest.IsActorDisabled(kOlava));
    }
}

// guest-ivarstead-fine-mouse-sweep (Skyrim 2026-11-22): a held copy's enable resets its inventory with no process;
// its outfit item, worn by our forced equip beside an equal unworn one, had its list freed twice (16059, 19694).
constexpr uint32_t kOutfitArmor = 0x00013952; // Steel Armor

SCENARIO("A held copy wearing its outfit beside a twin is shown again: no worn list is freed twice", "[copies]")
{
    Party party(1, OutdoorsWithOlava);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Host(), [&] {
        host.GetsItem(kOlava, kOutfitArmor, 1);
        host.OutfitPutsOn(kOlava, kOutfitArmor);
    });
    party.As(party.Guest(), [&] { guest.Actors.at(kOlava).Outfit.insert(kOutfitArmor); });
    party.Until([&] {
        return guest.IsActorCopy(kOlava) && guest.CountOf(kOlava, kOutfitArmor) == 2 && guest.Actors.at(kOlava).ForcedWorn.contains(kOutfitArmor);
    }, "the guest's copy wears one of her two outfit armors, by our equip");

    party.As(party.Host(), [&] { host.Actors.at(kOlava).Loaded = false; });
    party.Until([&] { return guest.IsActorDisabled(kOlava); }, "the guest's copy with no owner is hidden");
    WHEN("the session ends and the guest's reference is shown again")
    {
        party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(DisconnectedEvent{}); });
        REQUIRE_FALSE(guest.IsActorDisabled(kOlava));
        THEN("the engine freed her worn list into its twin once, not twice")
        {
            CHECK(guest.WornListsMerged == 1);
            CHECK(guest.WornListDoubleFrees == 0);
        }
    }
}

SCENARIO("A held copy wearing its outfit beside an unequal stack is shown again: its worn list stays", "[copies]")
{
    Party party(1, OutdoorsWithOlava);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Inventory::Entry tempered;
    tempered.BaseId = SessionIdOf(kOutfitArmor);
    tempered.Count = 1;
    tempered.ExtraHealth = 1.2f;
    party.As(party.Host(), [&] {
        host.OutfitPutsOn(kOlava, kOutfitArmor);
        host.GetsItem(kOlava, tempered);
    });
    party.As(party.Guest(), [&] { guest.Actors.at(kOlava).Outfit.insert(kOutfitArmor); });
    party.Until([&] {
        return guest.IsActorCopy(kOlava) && guest.CountOf(kOlava, kOutfitArmor) == 2 && guest.Actors.at(kOlava).ForcedWorn.contains(kOutfitArmor);
    }, "the guest's copy wears her outfit armor beside a tempered one");

    party.As(party.Host(), [&] { host.Actors.at(kOlava).Loaded = false; });
    party.Until([&] { return guest.IsActorDisabled(kOlava); }, "the guest's copy with no owner is hidden");
    party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(DisconnectedEvent{}); });
    REQUIRE_FALSE(guest.IsActorDisabled(kOlava));
    CHECK(guest.WornListsMerged == 0);
    CHECK(guest.WornListDoubleFrees == 0);
}
