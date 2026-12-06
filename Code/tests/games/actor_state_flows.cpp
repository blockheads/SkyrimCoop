#include "Party.h"
#include "Fixtures.h"
#include <animation/ActorStateRules.h>
#include <core/CopyRecords.h>
#include <core/SessionIds.h>
#include <Structs/ActorStatePart.h>

// Actor state as a record part (docs/design/one-simulator.md, piece 2): what an actor's owner set beside its graph
// reaches its copy whenever that copy appears.
namespace
{
constexpr uint32_t kCell = 0x31D2E;
constexpr uint32_t kGuard = 0xD8C56;
constexpr uint32_t kGuardBase = 0x3DEE0;
constexpr uint32_t kMerchant = 0x1A66B;
constexpr uint32_t kMerchantBase = 0x13BA1;
constexpr uint32_t kBleedout = 8u << 21;

// Both games have the two placed NPCs; aLate's reference is still loading on the guest.
auto TwoNpcs(uint32_t aLate)
{
    return [aLate](FakeEngine& aEngine) {
        SmokeWorld(aEngine);
        aEngine.PlaceNpc(kGuard, kGuardBase, kCell, {});
        aEngine.PlaceNpc(kMerchant, kMerchantBase, kCell, {});
        if (aLate && aEngine.Name != "Dovahkiin")
        {
            aEngine.Actors.at(aLate).Initializing = true;
            aEngine.Actors.at(aLate).Loaded = false;
        }
    };
}
// The actor state part aGame holds of the host's aFormId (its session id from the host).
ActorStatePart HeldPart(Party& aParty, World& aGame, uint32_t aFormId)
{
    uint32_t id = 0;
    aParty.As(aParty.Host(), [&] { id = Utils::GetSessionIdByFormId(aFormId).value_or(0); });
    ActorStatePart part;
    if (const RecordPart* cpPart = aGame.ctx().at<CopyRecords>().Find(id, RecordKind::kActorState))
        (void)FromPartBytes(cpPart->Bytes, part);
    return part;
}
} // namespace

SCENARIO("A copy made after its owner sneaked, blocked and went down stands so", "[actor-state][records]")
{
    // Sneak (37951) and block (39004, actions 45/47) are set by actions only, which a copy on its stream never plays;
    // bleedout by the owner's own code. The copy appears after all three.
    Party party(1, TwoNpcs(kGuard));
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kMerchant); }, "the spawns are through");
    REQUIRE_FALSE(guest.IsActorCopy(kGuard));

    auto& owner = host.Actors.at(kGuard);
    owner.State1 |= ActorStateRules::kSneaking | kBleedout;
    owner.State2 |= ActorStateRules::kWantBlocking;
    party.Until([&] { return (HeldPart(party, party.Guest(), kGuard).Flags1 & ActorStateRules::kSneaking) != 0; },
                "the guest holds the sneaking part while the reference loads");
    party.As(party.Guest(), [&] { guest.FinishLoading(kGuard); });
    party.Until([&] { return guest.IsActorCopy(kGuard); }, "the reference becomes the copy");
    const auto& cCopy = guest.Actors.at(kGuard);
    party.Until([&] { return (cCopy.State1 & ActorStateRules::kSneaking) != 0; }, "the copy sneaks");
    CHECK((cCopy.State1 & ActorStateRules::kLifeMask) == kBleedout);
    CHECK((cCopy.State2 & ActorStateRules::kWantBlocking) != 0);

    owner.State1 &= ~(ActorStateRules::kSneaking | kBleedout);
    party.Until([&] { return (cCopy.State1 & (ActorStateRules::kSneaking | ActorStateRules::kLifeMask)) == 0; }, "the copy stands up");
}

SCENARIO("A copy whose owner drew with no action it could replay shows its owner's hands", "[actor-state][weapon-draw]")
{
    // The draw's result reaches the copy as state (was InventoryService's 0.25 s convergence poll).
    Party party(1, TwoNpcs(0));
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kGuard); }, "the guest has the guard's copy");
    for (const bool cDraw : {true, false})
    {
        party.As(party.Host(), [&] { host.Draws(kGuard, cDraw); });
        party.Until([&] { return guest.GetWeaponState(kGuard) == (cDraw ? WeaponState::Drawn : WeaponState::Sheathed); },
                    cDraw ? "the copy's hands are up" : "the copy's hands are down");
    }
}

SCENARIO("A copy's kill move waits for its killer to appear", "[actor-state][kill-move][records]")
{
    // EnterKillMove (38613) records the victim's killer; on a copy it is entered from the record, with the killer's
    // copy, once that copy exists (R5).
    Party party(1, TwoNpcs(kMerchant));
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kGuard); }, "the guest has the guard's copy");
    REQUIRE_FALSE(guest.IsActorCopy(kMerchant));

    host.Actors.at(kGuard).InKillMove = true;
    host.Actors.at(kGuard).Killer = kMerchant;
    party.Until([&] { return HeldPart(party, party.Guest(), kGuard).InKillMove; }, "the guest holds the kill move part");
    party.Frame();
    const auto& cCopy = guest.Actors.at(kGuard);
    CHECK_FALSE(cCopy.InKillMove); // its killer is not here

    party.As(party.Guest(), [&] { guest.FinishLoading(kMerchant); });
    party.Until([&] { return guest.IsActorCopy(kMerchant); }, "the killer's copy appears");
    party.Until([&] { return cCopy.InKillMove; }, "the guard's copy enters the kill move");
    CHECK(cCopy.Killer == kMerchant);

    // Its owner left the kill move and no pair plays here (no clip, no KillMoveEnd to come): out of it, alive.
    host.Actors.at(kGuard).InKillMove = false;
    party.Until([&] { return !cCopy.InKillMove; }, "the copy leaves the kill move its owner left");
    CHECK_FALSE(cCopy.Dead);
    CHECK(cCopy.Killer == 0);
}

SCENARIO("A copy in its pair's clip keeps its kill move until its own end, whatever its owner's part says", "[actor-state][kill-move]")
{
    Party party(1, TwoNpcs(0));
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kGuard); }, "the guest has the guard's copy");
    host.Actors.at(kGuard).InKillMove = true;
    auto& copy = guest.Actors.at(kGuard);
    party.Until([&] { return copy.InKillMove; }, "the copy enters the kill move");
    copy.InPairClip = true;
    host.Actors.at(kGuard).InKillMove = false;
    party.Until([&] { return !HeldPart(party, party.Guest(), kGuard).InKillMove; }, "the guest holds the part out of it");
    for (int i = 0; i < 5; ++i)
        party.Frame();
    CHECK(copy.InKillMove); // its clip still plays
    copy.InPairClip = false;
    party.Until([&] { return !copy.InKillMove; }, "its clip over with no end event: out of it");
}

SCENARIO("A dying owner's dropped hands do not sheathe its copy before its death; a copy mid-draw is put right after", "[actor-state][weapon-draw]")
{
    Party party(1, TwoNpcs(0));
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kGuard); }, "the guest has the guard's copy");
    party.As(party.Host(), [&] { host.Draws(kGuard, true); });
    party.Until([&] { return guest.GetWeaponState(kGuard) == WeaponState::Drawn; }, "the copy's hands are up");

    // The copy is mid-sheathe (an animation of its own) when its owner's drawn hands are declared again.
    party.As(party.Host(), [&] { host.Draws(kGuard, false); });
    party.Until([&] { return guest.GetWeaponState(kGuard) == WeaponState::Sheathed; }, "the copy's hands are down");
    guest.Actors.at(kGuard).Weapon = WeaponState::Drawing;
    party.As(party.Host(), [&] { host.Draws(kGuard, true); });
    party.Until([&] { return HeldPart(party, party.Guest(), kGuard).HandsUp; }, "the guest holds the drawn part");
    for (int i = 0; i < 5; ++i)
        party.Frame();
    CHECK(guest.GetWeaponState(kGuard) == WeaponState::Drawing); // not cut short
    guest.Actors.at(kGuard).Weapon = WeaponState::Sheathed;       // its animation ended wrong
    party.Until([&] { return guest.GetWeaponState(kGuard) == WeaponState::Drawn; }, "the copy is put right after its animation");

    // Its owner dies: its hands drop (the engine's), and are not declared.
    host.Actors.at(kGuard).State1 |= uint32_t(ActorStateRules::kLifeDying) << 21;
    host.Actors.at(kGuard).Weapon = WeaponState::Sheathed;
    for (int i = 0; i < 20; ++i)
        party.Frame();
    CHECK(HeldPart(party, party.Guest(), kGuard).HandsUp);
    CHECK(guest.GetWeaponState(kGuard) == WeaponState::Drawn);
}

// dialogue-refused-start (traced 2026-12-06): stopcombat during the owner's draw asks for its sheathe each frame; the
// draw's end shows 3 for one frame (unread), then 4 until the sheathe is taken. The copy, on its own clock, finished its
// draw and did not take the sheathe: it stayed drawn against its sheathed owner.
SCENARIO("An owner sheathing as its draw ends declares its hands up and down: a copy left drawn is put right", "[actor-state][weapon-draw]")
{
    Party party(1, TwoNpcs(0));
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kGuard); }, "the guest has the guard's copy");
    auto& owner = host.Actors.at(kGuard);
    const auto cHold = [&](WeaponState aState, int aFrames) {
        owner.Weapon = aState;
        for (int i = 0; i < aFrames; ++i)
            party.Frame();
    };
    cHold(WeaponState::Drawing, 10);
    guest.Actors.at(kGuard).Weapon = WeaponState::Drawn; // the copy's own draw end, from its stream
    cHold(WeaponState::WantToSheathe, 20);
    cHold(WeaponState::Sheathing, 10);
    cHold(WeaponState::Sheathed, 0);
    party.Until([&] { return guest.GetWeaponState(kGuard) == WeaponState::Sheathed; }, "the copy's hands are down as its owner's",
                [&] { return std::format("copy weapon state {}", static_cast<int>(guest.GetWeaponState(kGuard))); });
}

SCENARIO("A copy whose draw the engine refused draws once it can, its owner's hands unchanged", "[actor-state][weapon-draw]")
{
    // 37279 (DrawWeaponMagicHands) leaves weapon state 1 when its action is refused (a graph not ready while its 3D
    // loads); nothing new comes from its owner, so the copy tries again (review of PR #82).
    Party party(1, TwoNpcs(0));
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kGuard); }, "the guest has the guard's copy");
    guest.Actors.at(kGuard).RefusesDraw = true;
    party.As(party.Host(), [&] { host.Draws(kGuard, true); });
    party.Until([&] { return guest.GetWeaponState(kGuard) == WeaponState::WantToDraw; }, "the copy's draw is refused");
    for (int i = 0; i < 10; ++i)
        party.Frame();
    guest.Actors.at(kGuard).RefusesDraw = false;
    party.Until([&] { return guest.GetWeaponState(kGuard) == WeaponState::Drawn; }, "the copy draws once it can");
}

SCENARIO("A faction its owner gives an actor later reaches its copy, and a copy made after", "[actor-state][factions][records]")
{
    // The engine raises nothing for a faction write (FactionEvents' hooks on 37686/37688/37677): a script's
    // SetFactionRank on the host's NPC is declared as its factions part.
    constexpr uint32_t cFaction = 0x5C84E;
    Party party(1, TwoNpcs(kMerchant));
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kGuard); }, "the guest has the guard's copy");
    REQUIRE_FALSE(guest.IsActorCopy(kMerchant));

    party.As(party.Host(), [&] {
        host.SetsFaction(kGuard, cFaction, 2);
        host.SetsFaction(kMerchant, cFaction, 1);
    });
    party.Until([&] { return guest.Factions[kGuard].contains(cFaction); }, "the guard's copy joins the faction");
    CHECK(guest.Factions[kGuard][cFaction] == 2);

    party.As(party.Guest(), [&] { guest.FinishLoading(kMerchant); });
    party.Until([&] { return guest.IsActorCopy(kMerchant); }, "the merchant's copy appears");
    party.Until([&] { return guest.Factions[kMerchant].contains(cFaction); }, "the merchant's copy is in it too");

    party.As(party.Host(), [&] { host.SetsFaction(kGuard, cFaction, -1); });
    party.Until([&] { return !guest.Factions[kGuard].contains(cFaction); }, "the guard's copy leaves it");
}

SCENARIO("A copy holding its owner's noise is quiet once it is this game's own again", "[actor-state][stealth]")
{
    // The owner's noise is held on its copy (ActorStateRules::CopyNoiseTimer, no countdown ends it): released mid-noise
    // (the guest leaves), the actor would stay heard for good.
    Party party(1, TwoNpcs(0));
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kGuard); }, "the guest has the guard's copy");
    party.As(party.Host(), [&] { host.SetActionValue(kGuard, 100); }); // a swing's noise, 37711
    const auto& cCopy = guest.Actors.at(kGuard);
    party.Until([&] { return cCopy.Noise == 100; }, "the guard's copy makes its noise");
    party.Leave(party.Guest());
    party.Until([&] { return !cCopy.Copy; }, "the guard is the guest's own again");
    CHECK(cCopy.Noise == 0);
}

SCENARIO("A resident NPC's alpha (including > 1.5 instant SetAlpha) and live alpha changes reach its copy", "[actor-state][records][alpha]")
{
    Party party(1, TwoNpcs(kGuard));
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kMerchant); }, "the spawns are through");
    REQUIRE_FALSE(guest.IsActorCopy(kGuard));

    auto& guardOwner = host.Actors.at(kGuard);
    guardOwner.Alpha = 2.25f;
    auto& merchantOwner = host.Actors.at(kMerchant);

    party.As(party.Guest(), [&] { guest.FinishLoading(kGuard); });
    party.Until([&] { return guest.IsActorCopy(kGuard); }, "the guard's copy appears");
    const auto& cGuardCopy = guest.Actors.at(kGuard);
    party.Until([&] { return std::fabs(cGuardCopy.Alpha - 2.25f) <= 1e-4f; }, "the guard's copy takes 2.25 alpha");

    const auto& cMerchantCopy = guest.Actors.at(kMerchant);
    merchantOwner.Alpha = 0.5f;
    party.Until([&] { return std::fabs(cMerchantCopy.Alpha - 0.5f) <= 1e-4f; }, "the merchant's copy takes 0.5 alpha");
    merchantOwner.Alpha = 1.0f;
    party.Until([&] { return std::fabs(cMerchantCopy.Alpha - 1.0f) <= 1e-4f; }, "the merchant's copy takes 1.0 alpha");
}

SCENARIO("A copy with 3D keeps pending alpha until process storage is ready", "[actor-state][records][alpha]")
{
    Party party(1, TwoNpcs(kGuard));
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kMerchant); }, "the spawns are through");

    host.Actors.at(kGuard).Alpha = 2.25f;
    guest.Actors.at(kGuard).HasAlpha = false;
    party.As(party.Guest(), [&] { guest.FinishLoading(kGuard); });
    party.Until([&] { return guest.IsActorCopy(kGuard); }, "the guard's copy appears without middleProcess");

    for (int i = 0; i < 4; ++i)
    {
        party.Step(party.Host());
        party.Step(party.Guest());
    }
    auto& guardCopy = guest.Actors.at(kGuard);
    REQUIRE(guardCopy.Alpha == 1.0f);

    // Owner alpha stays steady at 2.25f: once middleProcess is ready, the pending record must still apply.
    guardCopy.HasAlpha = true;
    party.Until([&] { return std::fabs(guardCopy.Alpha - 2.25f) <= 1e-4f; }, "the guard's copy applies pending 2.25 alpha");
}
