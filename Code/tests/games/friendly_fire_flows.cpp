// Friendly fire (docs/design/friendly-fire.md): a player's hit or spell on another player's copy goes to that
// player's game, which applies it to its real player; a teammate's kill is a real death, named in every chat.
#include "Fixtures.h"
#include <animation/ReplayState.h>
#include <movement/InterpolationSystem.h>

#include <core/SessionNoticeEvent.h>
#include <combat/MeleeStaggerEvent.h>
#include <death/DeathService.h>
#include <core/SessionIds.h>
#include <death/CriticalStageRules.h>
#include <core/FormIdComponent.h>
#include <animation/RemoteAnimationComponent.h>

namespace
{
constexpr uint32_t kFirebolt = 0x0001C789;
constexpr uint32_t kFireboltEffect = 0x00012EF7;

// aIn's copy of aOf's player (0: none yet).
uint32_t CopyOfPlayer(Party& aParty, World& aIn, World& aOf)
{
    uint32_t session = 0, copy = 0;
    aParty.As(aOf, [&] { session = Utils::GetSessionIdByFormId(FakeEngine::kPlayer).value_or(0); });
    if (session)
        aParty.As(aIn, [&] { copy = Utils::GetFormIdBySessionId(session); });
    return copy;
}

// aGame's chat lines about the session.
struct ChatNotices
{
    explicit ChatNotices(World& aGame)
        : Connection(aGame.GetDispatcher().sink<SessionNoticeEvent>().connect<&ChatNotices::On>(*this))
    {
    }
    void On(const SessionNoticeEvent& acNotice) { Lines.push_back(acNotice.Text); }
    [[nodiscard]] bool Has(const std::string& acLine) const { return std::ranges::find(Lines, acLine) != Lines.end(); }
    std::vector<std::string> Lines;
    entt::scoped_connection Connection;
};

float Health(const FakeEngine& aEngine)
{
    return aEngine.GetActorValue(FakeEngine::kPlayer, FakeEngine::kHealth);
}

// aAttacker's player strikes aVictim's player's copy on aAttacker's game, and aVictim's game sees its copy of the
// attacker replay the swing on its player (HitFrame -> DealDamage, as Skyrim does): the blow lands once.
void Strike(Party& aParty, World& aAttacker, World& aVictim, float aDamage)
{
    FakeEngine& attacker = Party::Engine(aAttacker);
    FakeEngine& victim = Party::Engine(aVictim);
    aParty.Until([&] { return CopyOfPlayer(aParty, aAttacker, aVictim) != 0 && CopyOfPlayer(aParty, aVictim, aAttacker) != 0; },
                 std::format("{}'s and {}'s games have each other's player", attacker.Name, victim.Name));
    const float cBefore = Health(victim);
    const uint32_t cCopy = CopyOfPlayer(aParty, aAttacker, aVictim);
    aParty.As(aAttacker, [&] { attacker.Strikes(FakeEngine::kPlayer, cCopy, aDamage); });
    aParty.As(aVictim, [&] { victim.Strikes(CopyOfPlayer(aParty, aVictim, aAttacker), FakeEngine::kPlayer, aDamage); });
    aParty.Until([&] { return Health(victim) == cBefore - aDamage; },
                 std::format("{}'s own player takes {}'s blow", victim.Name, attacker.Name));
    for (int i = 0; i < 10; ++i)
        aParty.Frame();
    INFO(victim.Name << "'s player took its copy's replayed swing as well");
    CHECK(Health(victim) == cBefore - aDamage);
}
} // namespace

SCENARIO_METHOD(PartyOfTwo<>, "A guest's sword on the host's player: the host's game applies it, and nobody turns on the guest",
         "[combat][friendly-fire]")
{
    const float cFull = Health(host);

    Strike(party, party.Guest(), party.Host(), 30.f);
    THEN("the guest's copy of the host took nothing itself, and the host's player ran no NPC's reaction")
    {
        CHECK(guest.GetActorValue(CopyOfPlayer(party, party.Guest(), party.Host()), FakeEngine::kHealth) <= cFull);
        CHECK(std::ranges::none_of(host.Reactions, [](const auto& acReaction) { return acReaction.first == FakeEngine::kPlayer; }));
    }
    party.Until([&] { return guest.GetActorValue(CopyOfPlayer(party, party.Guest(), party.Host()), FakeEngine::kHealth) == cFull - 30.f; },
                "the guest's copy of the host shows the host's health");
}

SCENARIO("The host's sword on a guest's player: the guest's game applies it", "[combat][friendly-fire]")
{
    Party party(1, SmokeWorld);
    Strike(party, party.Host(), party.Guest(), 25.f);
}

SCENARIO("A guest's sword on another guest's player: the host passes it to that guest's game", "[combat][friendly-fire]")
{
    Party party(2, SmokeWorld);
    const FakeEngine& host = Party::Engine(party.Host());
    const float cHostFull = Health(host);
    Strike(party, party.Guest(), party.Guest(1), 20.f);
    CHECK(Health(host) == cHostFull);
}

// friendly-fire-guest-lands-once's fireball: its explosion's own damage, dealt on both games, lands once.
SCENARIO_METHOD(PartyOfTwo<>, "A guest's explosion on the host's player lands once, though both games' explosions hit it",
                "[combat][friendly-fire]")
{
    party.Until([&] { return CopyOfPlayer(party, party.Guest(), party.Host()) && CopyOfPlayer(party, party.Host(), party.Guest()); },
                "both games have each other's player");
    const float cFull = Health(host);
    party.As(party.Guest(), [&] { guest.Explodes(FakeEngine::kPlayer, CopyOfPlayer(party, party.Guest(), party.Host()), 2.f); });
    party.As(party.Host(), [&] { host.Explodes(CopyOfPlayer(party, party.Host(), party.Guest()), FakeEngine::kPlayer, 2.f); });
    party.Until([&] { return Health(host) == cFull - 2.f; }, "the host's player takes the explosion");
    for (int i = 0; i < 10; ++i)
        party.Frame();
    CHECK(Health(host) == cFull - 2.f);
}

// Damage the host's swing reflects off the guest's copy lands on the host's player once: the host's own reflection
// (DealDamage, outside ProcessHit), not the guest's reflection of its copy of the swing too.
SCENARIO_METHOD(PartyOfTwo<>, "A reflection off a guest's player lands once, on the attacker's own game", "[combat][friendly-fire]")
{
    party.Until([&] { return CopyOfPlayer(party, party.Guest(), party.Host()) && CopyOfPlayer(party, party.Host(), party.Guest()); },
                "both games have each other's player");
    const float cFull = Health(host);
    party.As(party.Host(), [&] { host.Reflects(FakeEngine::kPlayer, CopyOfPlayer(party, party.Host(), party.Guest()), 5.f); });
    party.As(party.Guest(), [&] { guest.Reflects(CopyOfPlayer(party, party.Guest(), party.Host()), FakeEngine::kPlayer, 5.f); });
    for (int i = 0; i < 10; ++i)
        party.Frame();
    CHECK(Health(host) == cFull - 5.f);
}

SCENARIO_METHOD(PartyOfTwo<>, "A guest's fire bolt on the host's player burns the host's own player", "[magic][friendly-fire]")
{
    party.Until([&] { return CopyOfPlayer(party, party.Guest(), party.Host()) != 0; }, "the guest's game has the host's player");
    const float cFull = Health(host);

    const uint32_t cCopy = CopyOfPlayer(party, party.Guest(), party.Host());
    party.As(party.Guest(), [&] { guest.SpellHits(cCopy, FakeEngine::kPlayer, kFirebolt, kFireboltEffect, 40.f); });
    party.Until([&] { return Health(host) == cFull - 40.f; }, "the host's player takes the bolt");
    THEN("the effect landed on the host's player, from the guest's copy, with no NPC's reaction")
    {
        CHECK(std::ranges::any_of(host.Effects, [&](const auto& acEffect) {
            return acEffect.Target == FakeEngine::kPlayer && acEffect.Spell == kFirebolt &&
                   acEffect.Caster == CopyOfPlayer(party, party.Host(), party.Guest());
        }));
        CHECK(host.Reactions.empty());
    }
}

// friendly-fire-host-firebolt: the host's spell on a guest's player copy is applied by the guest's game.
SCENARIO_METHOD(PartyOfTwo<>, "The host's fire bolt on a guest's player burns the guest's own player", "[magic][friendly-fire]")
{
    party.Until([&] { return CopyOfPlayer(party, party.Host(), party.Guest()) != 0; }, "the host's game has the guest's player");
    const float cFull = Health(guest);

    const uint32_t cCopy = CopyOfPlayer(party, party.Host(), party.Guest());
    party.As(party.Host(), [&] { host.SpellHits(cCopy, FakeEngine::kPlayer, kFirebolt, kFireboltEffect, 40.f); });
    party.Until([&] { return Health(guest) == cFull - 40.f; }, "the guest's player takes the bolt");
    THEN("the effect landed on the guest's player, from its copy of the host, with no NPC's reaction")
    {
        CHECK(std::ranges::any_of(guest.Effects, [&](const auto& acEffect) {
            return acEffect.Target == FakeEngine::kPlayer && acEffect.Spell == kFirebolt &&
                   acEffect.Caster == CopyOfPlayer(party, party.Guest(), party.Host());
        }));
        CHECK(guest.Reactions.empty());
        CHECK(std::ranges::none_of(host.Effects, [&](const auto& acEffect) { return acEffect.Target == cCopy; }));
    }
    party.Until([&] { return host.GetActorValue(cCopy, FakeEngine::kHealth) == cFull - 40.f; },
                "the host's copy of the guest shows the guest's health");
}

SCENARIO("The host's Unrelenting Force with its disintegrate effect kills a guest: a real death, its game runs on",
         "[death][friendly-fire][magic]")
{
    // Dragonborn.esm's shout carries DLC2VoiceDisintegrateFFAimed: its script's DisintegrateEnd took the player's 3D,
    // and the guest's frame waited on its player's update for good (docs/re/systems/death-disintegrate.md).
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return CopyOfPlayer(party, party.Host(), party.Guest()) != 0; }, "the host's game has the guest's player");

    const uint32_t cCopy = CopyOfPlayer(party, party.Host(), party.Guest());
    party.As(party.Host(), [&] {
        host.SpellHits(cCopy, FakeEngine::kPlayer, FakeEngine::kUnrelentingForce3, FakeEngine::kDisintegrateEffect, Health(guest));
    });
    auto& death = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return death.Spectating() != 0; }, "the guest spectates once dead", [&] {
        return std::format("stalled {} dead {} stage {} 3d {}", guest.FrameStalled, guest.Actors.at(FakeEngine::kPlayer).Dead,
                           guest.Actors.at(FakeEngine::kPlayer).CriticalStage, guest.ActorHas3D(FakeEngine::kPlayer));
    });
    THEN("its player kept its body, hidden as the host's copy is: no ash pile, its 3D kept")
    {
        CHECK(guest.Actors.at(FakeEngine::kPlayer).CriticalStage == 0);
        CHECK(guest.AshPiles.empty());
        CHECK(guest.ActorHas3D(FakeEngine::kPlayer));
        CHECK(guest.Actors.at(FakeEngine::kPlayer).BodyHidden);
    }
    party.Until([&] { return !death.IsDown(); }, "the guest respawns", {}, nullptr, std::chrono::seconds(30));
    CHECK_FALSE(guest.Actors.at(FakeEngine::kPlayer).BodyHidden);
}

namespace
{
// The host's disintegrating shout kills aGuest's player; the guest's game hides its body until it respawns.
void ShoutsAshKill(Party& aParty)
{
    FakeEngine& host = Party::Engine(aParty.Host());
    FakeEngine& guest = Party::Engine(aParty.Guest());
    aParty.Until([&] { return CopyOfPlayer(aParty, aParty.Host(), aParty.Guest()) != 0; }, "the host's game has the guest's player");
    const uint32_t cCopy = CopyOfPlayer(aParty, aParty.Host(), aParty.Guest());
    aParty.As(aParty.Host(), [&] {
        host.SpellHits(cCopy, FakeEngine::kPlayer, FakeEngine::kUnrelentingForce3, FakeEngine::kDisintegrateEffect, Health(guest));
    });
    auto& death = aParty.Guest().ctx().at<DeathService>();
    aParty.Until([&] { return death.Spectating() != 0; }, "the guest spectates once dead");
}
} // namespace

SCENARIO("A guest disintegrated in first person: hidden through the camera's switches, the camera's roots after",
         "[death][friendly-fire][magic]")
{
    Party party(1, SmokeWorld);
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Guest(), [&] { guest.CameraEnters(true); });
    const auto& player = guest.Actors.at(FakeEngine::kPlayer);
    REQUIRE(player.BodyHidden); // first person: its camera's
    ShoutsAshKill(party);
    // The death camera's third-person update switches the roots: the dead body stays hidden.
    party.As(party.Guest(), [&] { guest.CameraEnters(false); });
    CHECK(player.BodyHidden);
    party.As(party.Guest(), [&] { guest.CameraEnters(true); });
    auto& death = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return !death.IsDown(); }, "the guest respawns", {}, nullptr, std::chrono::seconds(30));
    THEN("revived in first person, its third-person root is the camera's: hidden, and shown in third person")
    {
        CHECK_FALSE(guest.AshDead);
        CHECK(player.BodyHidden);
        CHECK_FALSE(player.FirstRootHidden);
        party.As(party.Guest(), [&] { guest.CameraEnters(false); });
        CHECK_FALSE(player.BodyHidden);
    }
}

SCENARIO("An ash script's end after the revive leaves the living guest shown", "[death][friendly-fire][magic]")
{
    Party party(1, SmokeWorld);
    FakeEngine& guest = Party::Engine(party.Guest());
    ShoutsAshKill(party);
    auto& death = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return !death.IsDown(); }, "the guest respawns", {}, nullptr, std::chrono::seconds(30));
    // DLC2AttachAshPileOnDeath25 waits twice before its end: it can come after the revive.
    party.As(party.Guest(), [&] { guest.SetCriticalStage(FakeEngine::kPlayer, CriticalStage::kDisintegrateEnd); });
    party.As(party.Guest(), [&] { guest.CameraEnters(false); });
    CHECK_FALSE(guest.AshDead);
    CHECK_FALSE(guest.Actors.at(FakeEngine::kPlayer).BodyHidden);
}

SCENARIO("The disintegrate effect turns an NPC to ash only if it dies while the effect lasts", "[death][magic]")
{
    constexpr uint32_t kPushEffect = 0x0007F82F; // VoiceUnrelentingForce3's first effect, no script
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    uint32_t pushed = 0, expired = 0, ashed = 0;
    party.As(party.Host(), [&] {
        pushed = host.LoadNpc(0x13BA1, kSmoke, {});
        expired = host.LoadNpc(0x13BA1, kSmoke, {});
        ashed = host.LoadNpc(0x13BA1, kSmoke, {});
        host.AddsTargetEffect(pushed, FakeEngine::kPlayer, FakeEngine::kUnrelentingForce3, kPushEffect, 10.f, false);
        host.AddsTargetEffect(expired, FakeEngine::kPlayer, FakeEngine::kUnrelentingForce3, FakeEngine::kDisintegrateEffect, 10.f, false);
    });
    const uint64_t cHit = World::Get().GetTick();
    party.Until([&] { return World::Get().GetTick() > cHit + 1100; }, "the disintegrate effect has run out");
    party.As(party.Host(), [&] {
        host.DamageActorHealth(pushed, FakeEngine::kPlayer, 10000.f);
        host.DamageActorHealth(expired, FakeEngine::kPlayer, 10000.f);
        host.AddsTargetEffect(ashed, FakeEngine::kPlayer, FakeEngine::kUnrelentingForce3, FakeEngine::kDisintegrateEffect, 10000.f, false);
    });
    CHECK(host.AshPiles == std::vector<uint32_t>{ashed});
    CHECK(host.Actors.at(ashed).CriticalStage == CriticalStage::kDisintegrateEnd);
    CHECK(host.Actors.at(pushed).CriticalStage == 0);
    CHECK(host.Actors.at(expired).CriticalStage == 0);
}

SCENARIO("A guest killed by another guest: a real death, spectating, and every chat names the killer",
         "[death][friendly-fire]")
{
    Party party(2, SmokeWorld);
    FakeEngine& victim = Party::Engine(party.Guest(1));
    const ChatNotices cHostChat(party.Host());
    const ChatNotices cKillerChat(party.Guest());
    party.Agree("all players are present");

    Strike(party, party.Guest(), party.Guest(1), Health(victim));
    auto& death = party.Guest(1).ctx().at<DeathService>();
    party.Until([&] { return death.IsDown(); }, "the victim goes down");
    CHECK(!victim.IsPlayerAlive());
    CHECK(victim.Actors.at(FakeEngine::kPlayer).KilledBy == CopyOfPlayer(party, party.Guest(1), party.Guest()));
    party.Until([&] { return cHostChat.Has("Aela was killed by Lydia.") && cKillerChat.Has("Aela was killed by Lydia."); },
                "every chat says who killed the victim");
    party.Until([&] { return death.Spectating() != 0; }, "the victim spectates once dead", [&] {
        std::string out = std::format("down {} dead {} dying {}; ", death.IsDown(), victim.Actors.at(FakeEngine::kPlayer).Dead,
                                      victim.Actors.at(FakeEngine::kPlayer).DyingFrames);
        for (const uint32_t cId : victim.CopiesOf())
            if (victim.Actors.at(cId).Player)
                out += std::format("copy {:X} dead {} 3d {}; ", cId, victim.Actors.at(cId).Dead, victim.ActorHas3D(cId));
        return out;
    });
}

namespace
{
// aAttacker's player starts a kill move on aVictim's player's copy, as PerformAction does on its game.
void StartKillMove(Party& aParty, World& aAttacker, World& aVictim, const char* acpEvent)
{
    FakeEngine& attacker = Party::Engine(aAttacker);
    ActionEvent action;
    action.ActionId = 0x13005;
    action.EventName = std::string("pa_") + acpEvent;
    action.TargetEventName = acpEvent;
    action.TargetId = CopyOfPlayer(aParty, aAttacker, aVictim);
    aParty.As(aAttacker, [&] { REQUIRE(attacker.PerformAnimation(FakeEngine::kPlayer, action)); });
}

// aOwner's player performs a plain action; its copy on aOther takes it after every action before it.
void CopyCatchesUp(Party& aParty, World& aOwner, World& aOther, uint32_t aIdle)
{
    FakeEngine& owner = Party::Engine(aOwner);
    FakeEngine& other = Party::Engine(aOther);
    ActionEvent action;
    action.ActionId = 0x959F9;
    action.IdleId = aIdle;
    action.EventName = "moveStop";
    aParty.As(aOwner, [&] { REQUIRE(owner.PerformAnimation(FakeEngine::kPlayer, action)); });
    const uint32_t cCopy = CopyOfPlayer(aParty, aOther, aOwner);
    aParty.Until([&] { return other.GetActorLatestAnimation(cCopy).IdleId == aIdle; }, "the copy caught up with its owner's actions");
}

// Both players act at once; each copy takes it after every action before it (aFrames: how long that took).
void BothCatchUp(Party& aParty, uint32_t aHostIdle, uint32_t aGuestIdle, int& aFrames)
{
    FakeEngine& host = Party::Engine(aParty.Host());
    FakeEngine& guest = Party::Engine(aParty.Guest());
    ActionEvent action;
    action.ActionId = 0x959F9;
    action.EventName = "moveStop";
    action.IdleId = aHostIdle;
    aParty.As(aParty.Host(), [&] { REQUIRE(host.PerformAnimation(FakeEngine::kPlayer, action)); });
    action.IdleId = aGuestIdle;
    aParty.As(aParty.Guest(), [&] { REQUIRE(guest.PerformAnimation(FakeEngine::kPlayer, action)); });
    const uint32_t cOnGuest = CopyOfPlayer(aParty, aParty.Guest(), aParty.Host());
    const uint32_t cOnHost = CopyOfPlayer(aParty, aParty.Host(), aParty.Guest());
    aParty.Until([&] { ++aFrames; return guest.GetActorLatestAnimation(cOnGuest).IdleId == aHostIdle &&
                                        host.GetActorLatestAnimation(cOnHost).IdleId == aGuestIdle; },
                 "both copies caught up with their owners' actions");
}
} // namespace

SCENARIO_METHOD(PartyOfTwo<>, "A kill move plays both halves on the victim's game", "[combat][friendly-fire][kill-move]")
{
    party.Until([&] { return CopyOfPlayer(party, party.Host(), party.Guest()) && CopyOfPlayer(party, party.Guest(), party.Host()); },
                "both games have the other's player");

    StartKillMove(party, party.Host(), party.Guest(), "KillMoveI");
    party.Until([&] { return host.Actors.at(FakeEngine::kPlayer).InKillMove; }, "the host grants the kill move");
    CopyCatchesUp(party, party.Host(), party.Guest(), 0x1000);
    CHECK(guest.Actors.at(FakeEngine::kPlayer).InKillMove);
    CHECK(guest.Actors.at(CopyOfPlayer(party, party.Guest(), party.Host())).InKillMove);

    // The victim's half comes back to the attacker's game: the same pair, which goes on.
    ActionEvent half;
    half.ActionId = 0x13005;
    half.EventName = "KillMoveI";
    half.TargetEventName = "pa_KillMoveI";
    half.TargetId = CopyOfPlayer(party, party.Guest(), party.Host());
    party.As(party.Guest(), [&] { guest.Actors.at(FakeEngine::kPlayer).InKillMove = false; REQUIRE(guest.PerformAnimation(FakeEngine::kPlayer, half)); });
    CopyCatchesUp(party, party.Guest(), party.Host(), 0x1001);
    CHECK(host.Actors.at(FakeEngine::kPlayer).InKillMove);
    CHECK(host.CollapsedPairs + guest.CollapsedPairs == 0);
}

SCENARIO("A victim's last move, sent before it heard of the kill move, leaves the pair alone", "[combat][friendly-fire][kill-move]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    party.Until([&] { return CopyOfPlayer(party, party.Host(), party.Guest()) && CopyOfPlayer(party, party.Guest(), party.Host()); },
                "both games have the other's player");

    StartKillMove(party, party.Host(), party.Guest(), "KillMove1HMBackStab");
    party.Until([&] { return host.Actors.at(CopyOfPlayer(party, party.Host(), party.Guest())).InKillMove; }, "the host grants the kill move");
    CopyCatchesUp(party, party.Guest(), party.Host(), 0x1000);
    CHECK(host.BrokenPairs == 0);
    CHECK(host.Actors.at(CopyOfPlayer(party, party.Host(), party.Guest())).InKillMove);
}

SCENARIO("A kill move's victim brushing a wall lives on to the clip's own kill", "[combat][friendly-fire][kill-move]")
{
    Party party(1, SmokeWorld);
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return CopyOfPlayer(party, party.Host(), party.Guest()) && CopyOfPlayer(party, party.Guest(), party.Host()); },
                "both games have the other's player");

    StartKillMove(party, party.Host(), party.Guest(), "KillMove1HMBackStab");
    party.Until([&] { return Party::Engine(party.Host()).Actors.at(FakeEngine::kPlayer).InKillMove; }, "the host grants the kill move");
    CopyCatchesUp(party, party.Host(), party.Guest(), 0x1000);
    REQUIRE(guest.Actors.at(FakeEngine::kPlayer).InKillMove);
    party.As(party.Guest(), [&] { guest.RagdollContact(FakeEngine::kPlayer); });
    CHECK(guest.IsPlayerAlive());
}

SCENARIO_METHOD(PartyOfTwo<>, "A player's copy dies at its clip's KillActor on the game holding the kill move's hold", "[combat][friendly-fire][kill-move]")
{
    party.Until([&] { return CopyOfPlayer(party, party.Host(), party.Guest()) && CopyOfPlayer(party, party.Guest(), party.Host()); },
                "both games have the other's player");
    StartKillMove(party, party.Host(), party.Guest(), "KillMove1HMGrappleStab");
    party.Until([&] { return host.Actors.at(FakeEngine::kPlayer).InKillMove; }, "the host grants the kill move");
    CopyCatchesUp(party, party.Host(), party.Guest(), 0x1000);
    const uint32_t cCopy = CopyOfPlayer(party, party.Host(), party.Guest());
    party.Until([&] { return host.Actors.at(cCopy).DiesByClip; }, "the host holds the hold");
    party.As(party.Host(), [&] {
        host.ClipKillActor(cCopy);
        CHECK_FALSE(host.PoseHeld(cCopy));
    });
    party.Frame();
    CHECK(host.Actors.at(cCopy).Dead);
    // Its owner's death, at its own clip's blow, finds it dead already.
    party.As(party.Guest(), [&] { guest.KillActor(FakeEngine::kPlayer); });
    for (int i = 0; i < 30; ++i)
        party.Frame();
    CHECK(host.Actors.at(cCopy).Dead);
}

SCENARIO("A kill move's victim copy out of its kill move at its blow keeps its ragdoll for its owner's death", "[combat][friendly-fire][kill-move][copy-ragdoll]")
{
    // Duo (kill-move-kills-guest, 2026-11-28): a person's victim clip sends PairEnd, KillMoveEnd and KillActor in one
    // update, so its copy is out of its kill move, alive, holding its pose; keyframing its ragdoll then (the cut-short
    // victim half's fix) made its death's fall flicker. Its counted kill says its death is coming.
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return CopyOfPlayer(party, party.Host(), party.Guest()) && CopyOfPlayer(party, party.Guest(), party.Host()); },
                "both games have the other's player");
    StartKillMove(party, party.Host(), party.Guest(), "KillMoveI");
    party.Until([&] { return host.Actors.at(FakeEngine::kPlayer).InKillMove; }, "the host grants the kill move");
    CopyCatchesUp(party, party.Guest(), party.Host(), 0x1000);
    const uint32_t cCopy = CopyOfPlayer(party, party.Host(), party.Guest());
    REQUIRE(host.Actors.at(cCopy).DynamicBodies);
    party.As(party.Host(), [&] { host.ClipEndsAtBlow(cCopy); });
    int frames = 0;
    party.Until([&] { return ++frames > 30; }, "half a second of its pose held");
    CHECK(host.Actors.at(cCopy).BodiesKeyframed == 0);
    party.As(party.Guest(), [&] { guest.KillActor(FakeEngine::kPlayer); });
    party.Until([&] { return host.Actors.at(cCopy).Dead; }, "the copy dies with its owner");
    CHECK(host.Actors.at(cCopy).BodiesKeyframed == 0);
}

SCENARIO("A copy still getting up keeps its simulated bodies though its owner already stands", "[copy-ragdoll][knockdown]")
{
    // Review of PR #167: the owner sends layer 0 once it stands, its copy may still be in knock state 6, which
    // IsInRagdollState (37491) leaves out, while 58291 still simulates its limbs (physics.md, Getting up).
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    party.Until([&] { return CopyOfPlayer(party, party.Host(), party.Guest()) != 0; }, "the host has the guest's player");
    const uint32_t cCopy = CopyOfPlayer(party, party.Host(), party.Guest());
    auto& copy = host.Actors.at(cCopy);
    copy.Rising = 5000; // frames: long past its owner's snapshots' playback delay
    copy.BodiesLayer = FakeEngine::kBipedLayer;
    copy.DynamicBodies = ~1u;
    FakeEngine& guest = Party::Engine(party.Guest());
    const uint32_t cMovements = copy.Movements;
    // Its owner walks on: its movement keeps coming.
    party.Until([&] {
        guest.Actors.at(FakeEngine::kPlayer).Position[0] += 2.f;
        return copy.Rising < 1000;
    }, "most of its get-up", {}, nullptr, std::chrono::seconds(20));
    REQUIRE(copy.Movements > cMovements + 10);
    CHECK(copy.DynamicBodies != 0);
    CHECK(copy.BodiesKeyframed == 0);
    party.Until([&] {
        guest.Actors.at(FakeEngine::kPlayer).Position[0] += 2.f;
        return copy.BodiesKeyframed > 0;
    }, "standing, its bodies its owner's again, keyframed", {}, nullptr, std::chrono::seconds(20));
    CHECK(copy.DynamicBodies == 0);
}

SCENARIO_METHOD(PartyOfTwo<>, "A kill move plays on a victim's game that has no room at the mark, and an attacker's own check still counts",
         "[combat][friendly-fire][kill-move]")
{
    party.Until([&] { return CopyOfPlayer(party, party.Host(), party.Guest()) && CopyOfPlayer(party, party.Guest(), party.Host()); },
                "both games have the other's player");

    guest.PairMarkBlocked = true;
    StartKillMove(party, party.Host(), party.Guest(), "KillMove1HMBackStab");
    party.Until([&] { return host.Actors.at(FakeEngine::kPlayer).InKillMove; }, "the host grants the kill move");
    CopyCatchesUp(party, party.Host(), party.Guest(), 0x1000);
    CHECK(guest.Actors.at(FakeEngine::kPlayer).InKillMove);

    host.Actors.at(FakeEngine::kPlayer).InKillMove = guest.Actors.at(FakeEngine::kPlayer).InKillMove = false;
    ActionEvent own;
    own.ActionId = 0x13005;
    own.EventName = "pa_KillMoveI";
    own.TargetEventName = "KillMoveI";
    own.TargetId = CopyOfPlayer(party, party.Guest(), party.Host());
    party.As(party.Guest(), [&] { guest.PerformAnimation(FakeEngine::kPlayer, own); });
    for (int i = 0; i < 10; ++i)
        party.Frame();
    CHECK_FALSE(guest.Actors.at(FakeEngine::kPlayer).InKillMove);
    CHECK_FALSE(host.Actors.at(FakeEngine::kPlayer).InKillMove);
}

namespace
{
// Crossed kill moves, aHostFirst's player a few frames ahead (same tick when aGap is 0); blows land on both games.
void CrossKillMoves(Party& aParty, bool aHostFirst, int aGap, uint32_t aStopsDropped)
{
    FakeEngine& host = Party::Engine(aParty.Host());
    FakeEngine& guest = Party::Engine(aParty.Guest());
    aParty.Until([&] { return CopyOfPlayer(aParty, aParty.Host(), aParty.Guest()) && CopyOfPlayer(aParty, aParty.Guest(), aParty.Host()); },
                 "both games have the other's player");
    host.PairBlows = guest.PairBlows = true;
    host.PairStopsDropped = guest.PairStopsDropped = aStopsDropped;
    World& first = aHostFirst ? aParty.Host() : aParty.Guest();
    World& second = aHostFirst ? aParty.Guest() : aParty.Host();
    StartKillMove(aParty, first, second, "KillMoveI");
    int frames = 0;
    if (aGap)
        aParty.Until([&] { return ++frames > aGap; }, "the second player swings a moment later");
    StartKillMove(aParty, second, first, "KillMoveD");
    aParty.Until([&] { return host.Actors.at(FakeEngine::kPlayer).InKillMove || guest.Actors.at(FakeEngine::kPlayer).InKillMove; },
                 "the host grants one of the crossed kill moves");
    int caught = 0;
    BothCatchUp(aParty, 0x1000, 0x1001, caught);
}
} // namespace

SCENARIO("Two players' kill moves cross: the first swing wins, on both games", "[combat][friendly-fire][kill-move]")
{
    const bool cHostFirst = GENERATE(true, false);
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    CrossKillMoves(party, cHostFirst, 5, 0);
    FakeEngine& winner = cHostFirst ? host : guest;
    FakeEngine& loser = cHostFirst ? guest : host;
    CHECK(host.CollapsedPairs + guest.CollapsedPairs == 0);
    CHECK(winner.Actors.at(FakeEngine::kPlayer).InPairClip);
    CHECK(loser.Actors.at(FakeEngine::kPlayer).InKillMove); // the winner's pair: it plays the victim's half
    CHECK(loser.Actors.at(FakeEngine::kPlayer).PairBlowIn == 0);

    party.Until([&] { return !host.IsPlayerAlive() || !guest.IsPlayerAlive(); }, "a blow lands");
    CHECK(winner.IsPlayerAlive());
    CHECK_FALSE(loser.IsPlayerAlive());
}

SCENARIO("A kill move's forwarded hit from its attacker is dropped while the move is live",
         "[combat][friendly-fire][kill-move][pair-hold]")
{
    // Skyrim (duo, kill-moves-cross, 2026-11-20): the host's ShortD clip's HitFrame reached the guest before its
    // game played the host's pair. A forwarded hit from the attacker of a live kill move on its victim is dropped
    // (never applied, even after the hold ends): the attacker's game's ActorKillRequest decides the death.
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return CopyOfPlayer(party, party.Host(), party.Guest()) && CopyOfPlayer(party, party.Guest(), party.Host()); },
                "both games have the other's player");
    const uint32_t cCopy = CopyOfPlayer(party, party.Host(), party.Guest());
    const float cHealthBefore = guest.GetActorValue(FakeEngine::kPlayer, FakeEngine::kHealth);
    guest.PairStopsDropped = 25; // the loser's own clip leaves slowly
    StartKillMove(party, party.Host(), party.Guest(), "KillMoveShortD");
    StartKillMove(party, party.Guest(), party.Host(), "KillMoveI");
    party.Until([&] { return host.Actors.at(cCopy).DiesByClip; }, "the host's hold is approved");

    // Attacker's hit arrives during the live kill move: dropped on the copy side, never damaging the victim.
    party.As(party.Host(), [&] { host.Strikes(FakeEngine::kPlayer, cCopy, 1000.f); });
    party.Until([&] { return guest.Actors.at(FakeEngine::kPlayer).InKillMove; }, "the loser's game plays the winner's pair");
    CHECK(guest.IsPlayerAlive());
    CHECK(guest.GetActorValue(FakeEngine::kPlayer, FakeEngine::kHealth) == Approx(cHealthBefore));

    // Even when the attacker leaves its animation and the hold ends without a kill, no dropped hit is applied later.
    party.As(party.Host(), [&] {
        host.Actors.at(FakeEngine::kPlayer).InKillMove = host.Actors.at(FakeEngine::kPlayer).InPair = false;
    });
    party.Until([&] { return !host.Actors.at(cCopy).DiesByClip; }, "the hold ends when the attacker leaves its animation");
    for (int i = 0; i < 10; ++i)
        party.Frame();
    CHECK(guest.IsPlayerAlive());
    CHECK(guest.GetActorValue(FakeEngine::kPlayer, FakeEngine::kHealth) == Approx(cHealthBefore));
}

SCENARIO("A kill move starts on its victim's game at playback, not behind a plain action its copy's graph clock holds back",
         "[combat][friendly-fire][kill-move]")
{
    // Skyrim (duo, kill-moves-cross, 2026-11-09): the host's pair played on the guest 330 ms after its swing. Its
    // moveStart, just before, waited on the copy's graph clock (ActionDue), and the pair waited behind it: the guest's
    // player died of the forwarded hit first, and the pair was refused.
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return CopyOfPlayer(party, party.Host(), party.Guest()) && CopyOfPlayer(party, party.Guest(), party.Host()); },
                "both games have the other's player");
    const uint32_t cCopy = CopyOfPlayer(party, party.Guest(), party.Host());
    CopyCatchesUp(party, party.Host(), party.Guest(), 0x1000); // anchors its next action
    // Its graph's clock falls behind its owner's ticks.
    const uint64_t cFrom = party.Guest().GetTick();
    guest.Actors.at(cCopy).GraphUpdating = false;
    party.Until([&] { return party.Guest().GetTick() >= cFrom + 200; }, "200 ms its graph does not step in");
    guest.Actors.at(cCopy).GraphUpdating = true;

    ActionEvent move;
    move.ActionId = 0x959F8;
    move.IdleId = 0x959FA;
    move.EventName = "moveStart";
    uint64_t swung = 0;
    party.As(party.Host(), [&] {
        REQUIRE(host.PerformAnimation(FakeEngine::kPlayer, move));
        swung = party.Host().GetTick();
    });
    StartKillMove(party, party.Host(), party.Guest(), "KillMoveI");
    party.Until([&] { return guest.Actors.at(FakeEngine::kPlayer).InKillMove; }, "the pair starts on the victim's game");
    uint64_t shown = 0;
    for (auto&& [entity, form, animation] : party.Guest().view<FormIdComponent, RemoteAnimationComponent>().each())
        if (form.Id == cCopy)
            shown = InterpolationSystem::PlaybackTick(party.Guest(), entity);
    INFO("the pair started showing its owner " << int64_t(shown) - int64_t(swung) << " ms after the swing");
    CHECK(shown < swung + 100);
}

SCENARIO_METHOD(PartyOfTwo<>, "Two players' kill moves on the same tick: both games pick the same winner", "[combat][friendly-fire][kill-move]")
{
    CrossKillMoves(party, true, 0, 0);
    party.Until([&] { return !host.IsPlayerAlive() || !guest.IsPlayerAlive(); }, "a blow lands");
    CHECK(host.IsPlayerAlive() != guest.IsPlayerAlive());
}

SCENARIO("Crossed kill moves: the winner's copy on the loser's game walks with its skeleton, not left on its victim half's ragdoll",
         "[combat][friendly-fire][kill-move][copy-ragdoll]")
{
    // Skyrim (duo, kill-moves-cross-frozen-copy, 2026-11-27): on the loser's game the winner's copy played the loser's
    // victim half (AddRagdollToWorld 42873, its bodies dynamic), the yield cut it short, and its owner's layer 0 took
    // the bodies out of the world: its skeleton stayed there, 300 units from the copy as it walked (78910).
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    CrossKillMoves(party, true, 5, 0);
    const uint32_t cCopy = CopyOfPlayer(party, party.Guest(), party.Host());
    party.Until([&] { return !guest.IsPlayerAlive(); }, "the host's blow lands");
    // Its clip's PairEnd and KillMoveEnd on each game (the fake ends no pair by itself).
    for (auto* pActor : {&host.Actors.at(FakeEngine::kPlayer), &guest.Actors.at(cCopy)})
        pActor->InKillMove = pActor->InPair = pActor->InPairClip = false;
    host.Actors.at(FakeEngine::kPlayer).Position[0] += 300.f;
    const float cTo = host.Actors.at(FakeEngine::kPlayer).Position[0];
    party.Until([&] { return std::abs(guest.Actors.at(cCopy).Position[0] - cTo) < 1.f; }, "the host's copy walks with it");
    INFO("its skeleton " << guest.SkeletonOff(cCopy) << " units from it");
    CHECK(guest.SkeletonOff(cCopy) < 1.f);
}

SCENARIO("A yielded clip that drops pairedStop never lands its blow", "[combat][friendly-fire][kill-move]")
{
    const uint32_t cDropped = GENERATE(5u, 1000u); // cleared by the resends; or a clip that outlasts them
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    guest.PairBlowFrames = 40; // the later swing's clip is shorter: its blow would land first
    CrossKillMoves(party, true, 5, cDropped);
    CHECK(guest.Actors.at(FakeEngine::kPlayer).InKillMove); // no losing clip ever started, so the winner's pair plays
    // A clip that outlasts the resends: the winner's held blow lands as its hold ends, at its clip's KillMoveEnd
    // (4 x PairBlowFrames after its blow).
    party.Until([&] { return !host.IsPlayerAlive() || !guest.IsPlayerAlive(); }, "a blow lands");
    CHECK(host.IsPlayerAlive());
    CHECK_FALSE(guest.IsPlayerAlive());
    INFO("the yielded blow is dropped whole (DealDamage), not told as a hit");
    CHECK(guest.HealthBarsShown.empty());
}

SCENARIO_METHOD(PartyOfTwo<>, "After yielding, a player's fresh swing lands", "[combat][friendly-fire][kill-move]")
{
    host.PairBlowFrames = guest.PairBlowFrames = 1000000; // the winner's blow is not this flow's
    CrossKillMoves(party, true, 5, 0);
    ActionEvent swing;
    swing.ActionId = 0x13005;
    swing.EventName = "attackStart";
    party.As(party.Guest(), [&] { REQUIRE(guest.PerformAnimation(FakeEngine::kPlayer, swing)); });
    Strike(party, party.Guest(), party.Host(), 10.f);
}

SCENARIO("A player's melee stagger reaches the victim's owner once", "[friendly-fire][melee-stagger]")
{
    Party party(2, SmokeWorld);
    party.Agree("all players and copies are present");
    const auto& attacker = Party::Engine(party.Guest());
    const bool cOtherGuest = GENERATE(false, true);
    World& victimGame = cOtherGuest ? party.Guest(1) : party.Host();
    auto& victim = Party::Engine(victimGame);
    uint32_t targetSession = 0, targetCopy = 0;
    party.As(victimGame, [&] { targetSession = *Utils::GetSessionIdByFormId(FakeEngine::kPlayer); });
    party.As(party.Guest(), [&] { targetCopy = Utils::GetFormIdBySessionId(targetSession); });
    REQUIRE(targetCopy);
    party.As(party.Guest(), [&] {
        party.Guest().GetDispatcher().trigger(MeleeStaggerEvent{targetCopy, FakeEngine::kPlayer, 0.75f});
    });
    party.Until([&] { return victim.Staggers.size() == 1; }, "the victim's own game staggers it");
    CHECK(std::get<0>(victim.Staggers[0]) == FakeEngine::kPlayer);
    CHECK(std::get<2>(victim.Staggers[0]) == Approx(0.75f));
    CHECK(attacker.Staggers.empty());
    const auto cHealth = victim.GetActorValue(FakeEngine::kPlayer, 24);
    for (int i = 0; i < 10; ++i)
        party.Frame();
    CHECK(victim.Staggers.size() == 1);
    CHECK(victim.GetActorValue(FakeEngine::kPlayer, 24) == cHealth);
}

// melee-bash-staggers-hosts-victim: the host's bash on a guest's player copy staggers that guest on its own game, once.
SCENARIO("The host's melee stagger on a guest's player reaches the guest's game once", "[friendly-fire][melee-stagger]")
{
    Party party(1, SmokeWorld);
    party.Agree("both players and copies are present");
    const auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    const uint32_t cCopy = CopyOfPlayer(party, party.Host(), party.Guest());
    REQUIRE(cCopy);
    const auto cHealth = Health(guest);
    party.As(party.Host(), [&] { party.Host().GetDispatcher().trigger(MeleeStaggerEvent{cCopy, FakeEngine::kPlayer, 0.75f}); });
    party.Until([&] { return guest.Staggers.size() == 1; }, "the guest's own game staggers its player");
    CHECK(std::get<0>(guest.Staggers[0]) == FakeEngine::kPlayer);
    CHECK(std::get<2>(guest.Staggers[0]) == Approx(0.75f));
    CHECK(host.Staggers.empty());
    for (int i = 0; i < 10; ++i)
        party.Frame();
    CHECK(guest.Staggers.size() == 1);
    CHECK(Health(guest) == cHealth);
}
