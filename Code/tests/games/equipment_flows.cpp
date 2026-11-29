// Equipment across games (InventoryService): what an owner's actor equips or unequips, its copies wear. Each ends
// with the actor checksum (Party::Agree), which compares what each copy wears with its owner's actor.
#include "Party.h"
#include <animation/GraphStream.h>
#include "Fixtures.h"
#include <core/CopyRecords.h>
#include <core/SessionIds.h>
#include <Structs/ActorStatePart.h>

namespace
{
constexpr uint32_t kSmoke = 0x00031D2E;
constexpr uint32_t kGuard = 0x0001A67C;
constexpr uint32_t kIronSword = 0x00012EB7;
constexpr uint32_t kSteelSword = 0x00013989;
constexpr uint32_t kIronDagger = 0x0001397E;
constexpr uint32_t kIronArmor = 0x00012E49;
constexpr uint32_t kIronHelmet = 0x00012E4D;
constexpr uint32_t kSteelArmor = 0x00013952;

// That game's copy of the other game's player.


bool Wears(const FakeEngine& acEngine, uint32_t aActor, uint32_t aItem, bool aLeft = false)
{
    for (const auto& [cMod, cBase, cLeft] : acEngine.Worn(aActor))
        if (cBase == aItem && cLeft == aLeft)
            return true;
    return false;
}
} // namespace

TEST_CASE("Players carry, equip, swap, draw and remove their own items", "[items][equipment]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopy(host) && PlayerCopy(guest); }, "each game has the other's player");
    party.Agree("the games agree on the players");
    const uint32_t cGuestCopy = PlayerCopy(host);
    const uint32_t cHostCopy = PlayerCopy(guest);

    INFO("carry and consume personal items");
    party.As(party.Guest(), [&] { guest.GetsItem(FakeEngine::kPlayer, 0xA, 10); });
    party.Until([&] { return host.CountOf(cGuestCopy, 0xA) == 10; }, "the copy carries ten lockpicks");
    CHECK(host.CountOf(FakeEngine::kPlayer, 0xA) == 0);
    party.Agree("the games agree on the lockpicks");
    party.As(party.Guest(), [&] { guest.LosesItem(FakeEngine::kPlayer, 0xA, 4); });
    party.Until([&] { return host.CountOf(cGuestCopy, 0xA) == 6; }, "the copy carries six lockpicks left");
    party.Agree("the games agree on the lockpicks left");

    INFO("equip and ready the guest's sword");
    party.As(party.Guest(), [&] {
        guest.GetsItem(FakeEngine::kPlayer, kIronSword, 1);
        guest.Equips(FakeEngine::kPlayer, kIronSword);
    });
    party.Until([&] { return Wears(host, cGuestCopy, kIronSword); }, "the host's copy holds the sword");
    party.Agree("the games agree on the guest's sword");
    // The fake has no graphs: retain the service's draw-state fallback check.
    party.As(party.Guest(), [&] { guest.Draws(FakeEngine::kPlayer, true); });
    party.Until([&] { return host.GetWeaponState(cGuestCopy) == WeaponState::Drawn; }, "the copy draws");
    party.Agree("the games agree on the guest's hands up");
    party.As(party.Guest(), [&] { guest.Draws(FakeEngine::kPlayer, false); });
    party.Until([&] { return host.GetWeaponState(cGuestCopy) == WeaponState::Sheathed; }, "the copy sheathes");
    party.Agree("the games agree on the guest's hands down");

    INFO("swap the right hand, put it away, then equip both hands");
    party.As(party.Guest(), [&] { guest.Equips(FakeEngine::kPlayer, kSteelSword); });
    party.Until([&] { return Wears(host, cGuestCopy, kSteelSword); }, "the copy holds the steel sword");
    party.Agree("the games agree on the steel sword alone");
    party.As(party.Guest(), [&] { guest.Equips(FakeEngine::kPlayer, kIronSword); });
    party.Until([&] { return Wears(host, cGuestCopy, kIronSword); }, "the copy holds the iron sword again");
    party.As(party.Guest(), [&] { guest.Unequips(FakeEngine::kPlayer, kIronSword); });
    party.Until([&] { return !Wears(host, cGuestCopy, kIronSword); }, "the copy lets the sword go");
    party.Agree("the games agree on empty hands");
    party.As(party.Guest(), [&] { guest.Equips(FakeEngine::kPlayer, kIronSword); });
    party.Until([&] { return Wears(host, cGuestCopy, kIronSword); }, "the sword is back before the left hand equips");
    party.As(party.Guest(), [&] { guest.Equips(FakeEngine::kPlayer, kIronDagger, FakeEngine::kLeftHand); });
    party.Until([&] { return Wears(host, cGuestCopy, kIronDagger, true); }, "the copy holds the dagger left");
    party.Agree("the games agree on both hands");
    party.As(party.Guest(), [&] { guest.Drops(FakeEngine::kPlayer, kIronSword, 1); });
    party.Until([&] { return host.CountOf(cGuestCopy, kIronSword) == 0; }, "the copy no longer carries the dropped sword");
    CHECK(!Wears(host, cGuestCopy, kIronSword));
    party.Agree("the games agree after dropping the sword");

    INFO("dress the host, remove its helmet, then swap armor with the helmet on");
    party.As(party.Host(), [&] {
        host.Equips(FakeEngine::kPlayer, kIronArmor, 0);
        host.Equips(FakeEngine::kPlayer, kIronHelmet, 0);
    });
    party.Until([&] { return Wears(guest, cHostCopy, kIronHelmet); }, "the copy wears the helmet");
    party.Agree("the games agree on iron armor and the helmet");
    party.As(party.Host(), [&] { host.Unequips(FakeEngine::kPlayer, kIronHelmet, 0); });
    party.Until([&] { return !Wears(guest, cHostCopy, kIronHelmet); }, "the copy takes the helmet off");
    party.Agree("the games agree on iron armor alone");
    party.As(party.Host(), [&] { host.Equips(FakeEngine::kPlayer, kIronHelmet, 0); });
    party.Until([&] { return Wears(guest, cHostCopy, kIronHelmet); }, "the copy wears its helmet again");
    party.As(party.Host(), [&] { host.Equips(FakeEngine::kPlayer, kSteelArmor, 0); });
    party.Until([&] { return Wears(guest, cHostCopy, kSteelArmor); }, "the copy wears steel armor");
    party.Agree("the games agree on steel armor and the helmet");

    party.As(party.Host(), [&] {
        host.GetsItem(FakeEngine::kPlayer, 0x64B31, 2);
        host.LosesItem(FakeEngine::kPlayer, 0x64B31, 1);
    });
    party.Until([&] { return guest.CountOf(cHostCopy, 0x64B31) == 1; }, "the copy carries one apple");
    CHECK(guest.CountOf(FakeEngine::kPlayer, 0x64B31) == 0);
    party.Agree("the games agree on the apple");
}

TEST_CASE("A host NPC carries gold and equips its sword", "[items][equipment]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());

    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");
    party.Agree("the games agree on the guard");
    party.As(party.Host(), [&] { host.GetsItem(guard, 0xF, 25); });
    party.Until([&] { return guest.CountOf(guest.CopiesOf(kGuard)[0], 0xF) == 25; }, "the copy carries the gold");
    party.Agree("the games agree on the guard's gold");


    party.As(party.Host(), [&] { host.Equips(guard, kSteelSword); });
    party.Until([&] { return Wears(guest, guest.CopiesOf(kGuard)[0], kSteelSword); }, "the guard's copy draws it");
    party.Agree("the games agree on the guard's sword");

    THEN("the copy takes nothing it is not sent")
    {
        const uint32_t cCopy = guest.CopiesOf(kGuard)[0];
        party.As(party.Guest(), [&] { guest.Equips(cCopy, kIronDagger, FakeEngine::kLeftHand); });
        CHECK(!Wears(guest, cCopy, kIronDagger, true));
    }
}

SCENARIO("An NPC's outfit put back on with no item change still dresses its copy", "[equipment]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    uint32_t guard = 0;
    party.As(party.Host(), [&] {
        guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f});
        host.GetsItem(guard, kSteelArmor, 1);
        host.Equips(guard, kSteelArmor, 0);
    });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1 && Wears(guest, guest.CopiesOf(kGuard)[0], kSteelArmor); },
                "the guard's copy wears its armor");

    // removeallitems: the armor comes off and out, each change raised; then the engine dresses it in its outfit again.
    party.As(party.Host(), [&] { host.LosesItem(guard, kSteelArmor, 1); });
    party.Until([&] { return !Wears(guest, guest.CopiesOf(kGuard)[0], kSteelArmor); }, "the copy takes the armor off");
    party.As(party.Host(), [&] { host.OutfitPutsOn(guard, kSteelArmor); });
    party.Until([&] { return Wears(guest, guest.CopiesOf(kGuard)[0], kSteelArmor); }, "the copy wears the outfit again");
    party.Agree("the games agree on the dressed guard");
}

SCENARIO("A guest joining gets the host's player as it is dressed", "[equipment]")
{
    Party party(1, SmokeWorld, false);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Host(), [&] {
        host.Equips(FakeEngine::kPlayer, kSteelSword);
        host.Equips(FakeEngine::kPlayer, kIronArmor, 0);
    });

    party.Join(party.Guest());
    party.Until([&] { return PlayerCopy(guest) != 0; }, "the guest's game has the host's player");
    THEN("its copy wears the sword and the armor")
    {
        party.Agree("the games agree on the host's player");
        CHECK(Wears(guest, PlayerCopy(guest), kSteelSword));
        CHECK(Wears(guest, PlayerCopy(guest), kIronArmor));
    }
}

SCENARIO("A guest joining sees the host's player with its weapon drawn", "[equipment]")
{
    Party party(1, SmokeWorld, false);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Host(), [&] { host.Draws(FakeEngine::kPlayer, true); });

    party.Join(party.Guest());
    party.Until([&] { return PlayerCopy(guest) != 0; }, "the guest's game has the host's player");
    party.Agree("the guest's copy of the host's player has its hands up");
}

SCENARIO("A copy on its owner's graph stream shows hands its owner raised with no action of its own", "[equipment][players]")
{
    // Skyrim (duo, hands-survive-reload-host-player and late-join-client, 2026-11-11): a fresh copy took its owner's
    // graph from a sync point, hands up, with weapon state 0. The convergence's forced draw was refused every 0.25 s
    // (a copy on the stream drops its own events, 63591's hook), leaving weapon state 1 for good (37279).
    Party party(1, SmokeWorld, false);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    for (auto* engine : {&host, &guest})
        engine->Graph = FakeGraphRules{};
    party.As(party.Host(), [&] { host.Actors.at(FakeEngine::kPlayer).GraphState = "Standing"; });
    party.Join(party.Guest());
    party.Until([&] { return PlayerCopy(guest) != 0; }, "the guest's game has the host's player");
    guest.Actors.at(PlayerCopy(guest)).GraphState = "Standing";
    party.Until([&] { return party.Guest().GetGraphStreams().OnStream(PlayerCopy(guest)); }, "its copy is on its owner's stream");

    for (const bool cUp : {true, false})
    {
        party.As(party.Host(), [&] { host.Draws(FakeEngine::kPlayer, cUp); });
        party.Until([&] { return guest.Actors.at(PlayerCopy(guest)).Weapon == (cUp ? WeaponState::Drawn : WeaponState::Sheathed); },
                    cUp ? "its copy has its hands up" : "its copy has its hands down");
    }
    party.Agree("the guest's copy of the host's player has its owner's hands");
}

SCENARIO("A copy put right before its stream starts ends drawn", "[equipment][players][weapon-draw]")
{
    // Skyrim (late-join-client, 2026-11-22, 3 of 4): the copy's hands were put up off its stream (37279: weapon state
    // 2), its stream's sync point then replaced its graph and its weaponDraw (42824) never came: 2 for good.
    Party party(1, SmokeWorld, false);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    for (auto* engine : {&host, &guest})
        engine->Graph = FakeGraphRules{};
    // Its stream starts inside its draw clip, as on the duo; the fake's stream takes some hundred frames to start.
    guest.WeaponClipFrames = 2000;
    party.As(party.Host(), [&] {
        host.Actors.at(FakeEngine::kPlayer).GraphState = "Standing";
        host.Draws(FakeEngine::kPlayer, true);
    });
    party.Join(party.Guest());
    party.Until([&] { return PlayerCopy(guest) != 0; }, "the guest's game has the host's player");
    const uint32_t cCopy = PlayerCopy(guest);
    party.Until([&] { return guest.Actors.at(cCopy).Weapon == WeaponState::Drawing; }, "its hands are put up off its stream");
    guest.Actors.at(cCopy).GraphState = "Standing";
    party.Until([&] { return party.Guest().GetGraphStreams().OnStream(cCopy); }, "its copy is on its owner's stream");
    party.Until([&] { return guest.Actors.at(cCopy).Weapon == WeaponState::Drawn; }, "its copy ends drawn");
    party.Agree("the guest's copy of the host's player has its hands up");
}

SCENARIO("A copy mid-draw whose owner sheathed before its stream starts ends sheathed", "[equipment][players][weapon-draw]")
{
    // A draw 37279 took (state 2) whose own end (42824) the sync point cut off, its owner's hands down since.
    Party party(1, SmokeWorld, false);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    for (auto* engine : {&host, &guest})
        engine->Graph = FakeGraphRules{};
    guest.WeaponClipFrames = 2000;
    party.As(party.Host(), [&] {
        host.Actors.at(FakeEngine::kPlayer).GraphState = "Standing";
        host.Draws(FakeEngine::kPlayer, true);
    });
    party.Join(party.Guest());
    party.Until([&] { return PlayerCopy(guest) != 0; }, "the guest's game has the host's player");
    const uint32_t cCopy = PlayerCopy(guest);
    party.Until([&] { return guest.Actors.at(cCopy).Weapon == WeaponState::Drawing; }, "its hands are put up off its stream");
    party.As(party.Host(), [&] { host.Draws(FakeEngine::kPlayer, false); });
    guest.Actors.at(cCopy).GraphState = "Standing";
    party.Until([&] { return party.Guest().GetGraphStreams().OnStream(cCopy); }, "its copy is on its owner's stream");
    party.Until([&] { return guest.Actors.at(cCopy).Weapon == WeaponState::Sheathed; }, "its copy ends sheathed");
}

SCENARIO("A copy whose owner turns back from a werewolf plays no sheathe of its own", "[equipment][players][copy-looks]")
{
    // Skyrim (host-beast-form-stays-host, 2026-11-28): the owner's hands-down record reaches the copy before its looks.
    constexpr uint32_t cWerewolf = 0xCDD84, cNord = 0x13746;
    Party party(1, SmokeWorld, false);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    for (auto* engine : {&host, &guest})
    {
        engine->Graph = FakeGraphRules{};
        engine->RaceProjects = {{cWerewolf, 2}};
    }
    party.As(party.Host(), [&] { host.Actors.at(FakeEngine::kPlayer).GraphState = "Standing"; });
    party.Join(party.Guest());
    party.Until([&] { return PlayerCopy(guest) != 0; }, "the guest's game has the host's player");
    const uint32_t cCopy = PlayerCopy(guest);
    guest.Actors.at(cCopy).GraphState = "Standing";
    party.Until([&] { return party.Guest().GetGraphStreams().OnStream(cCopy); }, "its copy is on its owner's stream");

    party.As(party.Host(), [&] {
        host.PlayerSwitchesRace(cWerewolf);
        host.Draws(FakeEngine::kPlayer, true); // a beast's hands are up
    });
    party.Until([&] { return guest.Actors.at(cCopy).GraphProject == 2 && party.Guest().GetGraphStreams().OnStream(cCopy) &&
                             guest.Actors.at(cCopy).Weapon == WeaponState::Drawn; },
                "its copy is a werewolf on its owner's stream, hands up");
    const uint32_t cOwnActions = guest.Actors.at(cCopy).OwnWeaponActions;
    party.As(party.Host(), [&] { host.PlayerSwitchesRace(cWerewolf); }); // its own race again: nothing changes
    CHECK(host.Actors.at(FakeEngine::kPlayer).Weapon == WeaponState::Drawn);

    guest.BlockAppearance = true; // its looks come after its record
    party.As(party.Host(), [&] { host.PlayerSwitchesRace(cNord); });
    uint32_t id = 0;
    party.As(party.Host(), [&] { id = Utils::GetSessionIdByFormId(FakeEngine::kPlayer).value_or(0); });
    party.Until([&] {
        ActorStatePart part;
        const RecordPart* cpPart = party.Guest().ctx().at<CopyRecords>().Find(id, RecordKind::kActorState);
        return guest.AppearanceAttempts > 0 && cpPart && FromPartBytes(cpPart->Bytes, part) && !part.HandsUp;
    }, "its owner's hands down reach it before its looks");
    for (int i = 0; i < 30; ++i)
        party.Frame(); // its record's turn in ActorStateService
    guest.BlockAppearance = false;
    party.Until([&] { return guest.Actors.at(cCopy).GraphProject == 1 && party.Guest().GetGraphStreams().OnStream(cCopy) &&
                             guest.Actors.at(cCopy).Weapon == WeaponState::Sheathed; },
                "its copy is a person again on its owner's stream, hands down");
    CHECK(guest.Actors.at(cCopy).OwnWeaponActions == cOwnActions);
    party.Agree("the guest's copy of the host's player is its owner's");
}

SCENARIO("A quest's outfit rebuild cannot leave a player's copy partly undressed", "[equipment][outfit-rebuild]")
{
    Party party(1, SmokeWorld);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopy(host) != 0; }, "the guest's player has a copy");
    party.As(party.Guest(), [&] {
        for (const auto item : {kIronArmor, kIronHelmet, kIronSword})
        {
            guest.GetsItem(FakeEngine::kPlayer, item, 1);
            guest.Equips(FakeEngine::kPlayer, item, item == kIronSword ? FakeEngine::kRightHand : 0);
        }
    });
    const auto cCopy = PlayerCopy(host);
    party.Until([&] { return Wears(host, cCopy, kIronArmor) && Wears(host, cCopy, kIronHelmet) && Wears(host, cCopy, kIronSword); },
                "the copy wears the owner's outfit and holds its weapon");
    const GameId cSpell{0, 0x12FCC};
    party.As(party.Guest(), [&] { guest.EquipsSpell(FakeEngine::kPlayer, cSpell, 0); });
    party.Until([&] { return host.GetActorEquipment(cCopy).CurrentMagicEquipment.LeftHandSpell == cSpell; }, "the copy readies the owner's spell");
    const auto cInventory = host.GetActorInventory(cCopy);
    // 418622 strips the copy past our hooks; nothing its owner sends follows.
    party.As(party.Host(), [&] { host.RebuildCopyEquipment(cCopy, kIronArmor); });
    REQUIRE(Wears(host, cCopy, kIronArmor));
    REQUIRE_FALSE(Wears(host, cCopy, kIronHelmet));
    REQUIRE_FALSE(Wears(host, cCopy, kIronSword));
    party.Until([&] { return Wears(host, cCopy, kIronHelmet) && Wears(host, cCopy, kIronSword); }, "the copy wears its owner's set again");
    CHECK(Wears(host, cCopy, kIronArmor));
    CHECK(Wears(host, cCopy, kIronHelmet));
    CHECK(Wears(host, cCopy, kIronSword));
    CHECK(host.GetActorEquipment(cCopy).CurrentMagicEquipment.LeftHandSpell == cSpell);
    for (const auto& item : cInventory.Entries)
        CHECK(host.CountOf(cCopy, item.BaseId.BaseId) == item.Count);
}

TEST_CASE("An actual equip brings the owner's queued ammo to its copy immediately", "[equipment][queued-ammo]")
{
    constexpr uint32_t cArrow = 0x10E2DE;
    Party party(1, SmokeWorld);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    for (auto* engine : {&host, &guest})
        engine->ItemForms[cArrow] = {42};
    party.Until([&] { return PlayerCopy(host) != 0; }, "the guest's copy appears");
    const auto cCopy = PlayerCopy(host);
    party.As(party.Guest(), [&] {
        guest.GetsItem(FakeEngine::kPlayer, cArrow, 12);
        guest.GetsItem(FakeEngine::kPlayer, kIronSword, 1);
        // Native queued equipment has no hook event; the following actual equip does (Lydia's bow).
        for (auto& entry : guest.Actors.at(FakeEngine::kPlayer).Items.Entries)
            if (entry.BaseId.BaseId == cArrow)
                entry.ExtraWorn = true;
        guest.Equips(FakeEngine::kPlayer, kIronSword, FakeEngine::kRightHand);
    });
    party.Until([&] { return Wears(host, cCopy, cArrow); }, "queued ammo accompanies the actual equip",
                {}, nullptr, std::chrono::seconds(1));
    CHECK(host.CountOf(cCopy, cArrow) == 12);
    CHECK(Wears(host, cCopy, kIronSword));
}

TEST_CASE("Aela's torch survives full equipment repair in its native slot", "[equipment][torch-repair]")
{
    constexpr uint32_t cTorch = 0x1D4EC; // an equip marks it worn left (17619, measured: hand-slots.md)
    Party party(1, SmokeWorld);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    for (auto* engine : {&host, &guest}) engine->ItemForms[cTorch] = {FakeEngine::kLight};
    party.Until([&] { return PlayerCopy(host) != 0; }, "the owner has a copy");
    const auto cCopy = PlayerCopy(host);
    party.As(party.Guest(), [&] {
        guest.GetsItem(FakeEngine::kPlayer, cTorch, 1);
        guest.GetsItem(FakeEngine::kPlayer, kIronSword, 1);
        guest.Equips(FakeEngine::kPlayer, cTorch, 0);
        guest.Equips(FakeEngine::kPlayer, kIronSword, FakeEngine::kRightHand);
    });
    party.Until([&] { return Wears(host, cCopy, cTorch, true) && Wears(host, cCopy, kIronSword); }, "the copy holds its torch and weapon");
    party.As(party.Host(), [&] { host.RebuildCopyEquipment(cCopy, kIronSword); });
    REQUIRE_FALSE(Wears(host, cCopy, cTorch, true));
    party.As(party.Guest(), [&] { guest.Equips(FakeEngine::kPlayer, kIronSword, FakeEngine::kRightHand); });
    party.Until([&] { return Wears(host, cCopy, cTorch, true); }, "the unchanged owner torch is repaired", {}, nullptr, std::chrono::seconds(1));
    CHECK(Wears(host, cCopy, kIronSword));
    CHECK(host.CountOf(cCopy, cTorch) == 1);
}

SCENARIO("A player's copy holds its owner's spell after party travel", "[equipment][hand-spell][travel]")
{
    constexpr uint32_t kSinkhole = 0x0009C5E1;
    const GameId cHealing{0, 0x12FCC};
    Party party(1, SmokeWorld);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.As(party.Host(), [&] { host.EquipsSpell(FakeEngine::kPlayer, cHealing, 0); });
    party.Until([&] { return PlayerCopy(guest) != 0; }, "the guest's game has the host's player");
    const auto cHands = [&] { return guest.GetActorEquipment(PlayerCopy(guest)).CurrentMagicEquipment.LeftHandSpell; };
    party.Until([&] { return cHands() == cHealing; }, "the copy holds the host's spell");

    party.As(party.Host(), [&] { host.PlayerTravels(kSinkhole, {100.f, 200.f, 0.f}); });
    party.Until([&] { return guest.Actors.at(FakeEngine::kPlayer).Cell == kSinkhole && guest.Actors.at(PlayerCopy(guest)).Cell == kSinkhole; },
                "the party arrives in the sinkhole");
    party.Until([&] { return cHands() == cHealing; }, "the copy holds the host's spell again", {}, nullptr, std::chrono::seconds(5));
}

SCENARIO("A player's copy whose 3D comes back holds its owner's spell, not only selects it", "[equipment][hand-spell][travel]")
{
    // Seen 2026-11-07 after a trip into Whiterun: the copy's spell selected, its hand empty (copy-hand-spells.md).
    const GameId cHealing{0, 0x12FCC};
    Party party(1, SmokeWorld);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.As(party.Host(), [&] { host.EquipsSpell(FakeEngine::kPlayer, cHealing, 0); });
    party.Until([&] { return PlayerCopy(guest) != 0; }, "the guest's game has the host's player");
    const uint32_t cCopy = PlayerCopy(guest);
    const auto cHeld = [&] { return guest.GetEquippedWeaponFormId(cCopy, 0); };
    party.Until([&] { return cHeld() == cHealing.BaseId; }, "the copy holds the host's spell");

    // The trip unloads the copy's 3D (Actor::Set3D 37178 reverts its hand spells); the new place loads it again.
    party.As(party.Guest(), [&] { guest.Unload3D(cCopy); });
    CHECK(cHeld() == 0);
    party.As(party.Guest(), [&] { guest.Load3D(cCopy); });
    party.Until([&] { return cHeld() == cHealing.BaseId; }, "the copy's hand holds the spell once its 3D is back", {}, nullptr,
                std::chrono::seconds(5));
}

TEST_CASE("An NPC that readies its weapon while its copy loads keeps it ready on the copy", "[equipment][weapon-draw]")
{
    // Skyrim (a wolf fight): the copy's 3D load reset its owner's hands from the spawn over a newer draw, and the guest
    // sheathed it (animation-replay-recovery.md, "Why copies refuse", 4).
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    guest.MadeActors3D = false; // the copy's 3D loads later
    uint32_t wolf = 0;
    party.As(party.Host(), [&] { wolf = host.LoadNpc(0x23ABE, kSmoke, {}); });
    party.Until([&] { return guest.CopiesOf(0x23ABE).size() == 1; }, "the wolf's copy is made, waiting for its 3D");
    const uint32_t cCopy = guest.CopiesOf(0x23ABE).front();
    REQUIRE_FALSE(guest.ActorHas3D(cCopy));
    party.As(party.Host(), [&] { host.Draws(wolf, true); });
    for (int i = 0; i < 30; ++i)
        party.Frame(); // its draw reaches the guest before the copy's 3D
    guest.Actors.at(cCopy).Loaded = true;
    party.Until([&] { return guest.ActorHas3D(cCopy); }, "the copy's 3D loads");
    party.Until([&] { return guest.GetWeaponState(cCopy) == WeaponState::Drawn; }, "the copy's hands are up, as its owner's");
    for (int i = 0; i < 60; ++i)
        party.Frame();
    CHECK(guest.GetWeaponState(cCopy) == WeaponState::Drawn);
}
