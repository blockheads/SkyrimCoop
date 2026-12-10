#include <array>
#include <utility>
#include <catch2/catch.hpp>
#include <Messages/CharacterMessages.h>
#include <animation/ReplayState.h>

TEST_CASE("One decision governs a copy's due paired action", "[copies][replay-state][kill-move]")
{
    using namespace ReplayState;
    struct Row
    {
        const char* Name = "";
        PairInput In{};
        PairStep Expected = PairStep::kSkip;
    };
    constexpr std::array<Row, 13> cRows{{
        {"victim's half left to attacker's pair here", {.TargetKillMove = true, .PartnerHere = true}, PairStep::kSkip},
        {"victim's half with no attacker here is taken", {.TargetKillMove = true, .PartnerHere = false}, PairStep::kTake},
        {"kill move without Busy is remembered", {.KillMove = true, .BusyHeld = false, .PartnerHere = true}, PairStep::kRemember},
        {"local partner on stream holds the stream off", {.KillMove = true, .BusyHeld = true, .PartnerHere = true, .OnStream = true, .GraphReady = true}, PairStep::kHoldStream},
        {"local partner waits until graph is ready", {.KillMove = true, .BusyHeld = true, .PartnerHere = true, .GraphReady = false}, PairStep::kWait},
        {"local partner free starts the kill move", {.KillMove = true, .BusyHeld = true, .PartnerHere = true, .GraphReady = true}, PairStep::kStartPair},
        {"local partner in a losing kill move yields to held one", {.KillMove = true, .BusyHeld = true, .PartnerHere = true, .PartnerInKillMove = true, .GraphReady = true}, PairStep::kYield},
        {"local non-kill-move pair starts when partner is free", {.PartnerHere = true, .GraphReady = true}, PairStep::kStartPair},
        {"local non-kill-move pair skipped while partner in kill move", {.PartnerHere = true, .PartnerInKillMove = true, .GraphReady = true}, PairStep::kSkip},
        {"two copies in a kill move enter kill-move flags", {.KillMove = true, .BusyHeld = true, .PartnerHere = true, .PartnerIsCopy = true}, PairStep::kEnterKillMove},
        {"two copies in a mount pair are taken", {.PartnerHere = true, .PartnerIsCopy = true}, PairStep::kTake},
        {"local mount pair is taken without StartPair", {.PartnerHere = true, .PartnerIsMount = true, .GraphReady = true}, PairStep::kTake},
        {"kill move with absent partner is taken", {.KillMove = true, .BusyHeld = true, .PartnerHere = false}, PairStep::kTake},
    }};
    for (const auto& r : cRows)
    {
        INFO(r.Name);
        CHECK(DecidePair(r.In) == r.Expected);
    }
}

TEST_CASE("A blocked mark refuses an owner's pair, never a replayed one", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::PairMarkClear(true, false));
    CHECK_FALSE(ReplayState::PairMarkClear(false, false));
    CHECK(ReplayState::PairMarkClear(false, true));
}

TEST_CASE("A yielded clip's blow is dropped until its player attacks anew", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::CancelledBlow(true));
    CHECK_FALSE(ReplayState::CancelledBlow(false));
    CHECK(ReplayState::StartsAttack("attackStart"));
    CHECK(ReplayState::StartsAttack("attackPowerStartLeft"));
    CHECK(ReplayState::StartsAttack("pa_KillMoveI"));
    CHECK_FALSE(ReplayState::StartsAttack("KillMoveI")); // the victim's half
    CHECK_FALSE(ReplayState::StartsAttack("moveStop"));
}

TEST_CASE("pairedStop is sent again only while the cancelled clip plays", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::ResendPairStop(1, false, true));
    CHECK_FALSE(ReplayState::ResendPairStop(0, false, true));
    CHECK_FALSE(ReplayState::ResendPairStop(1, true, true)); // a new kill move
    CHECK_FALSE(ReplayState::ResendPairStop(1, false, false));
}

TEST_CASE("Contact kills a kill move's victim only when both halves are this game's", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::ContactKills(false));
    CHECK_FALSE(ReplayState::ContactKills(true));
}

TEST_CASE("A copy holds its pose until its owner's death, or its time", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::PoseHeld(100, 200, false));
    CHECK_FALSE(ReplayState::PoseHeld(200, 200, false));
    CHECK_FALSE(ReplayState::PoseHeld(100, 200, true));
    CHECK_FALSE(ReplayState::PoseHeld(100, 0, false));
}

TEST_CASE("A copy getting off its mount is on its own body until its sit state leaves wants-to-stand", "[replay][graph-stream]")
{
    // Nothing else marks it: a copy's exit sets no GETTING_ON_OFF_MOUNT (Actor::Dismount 37906 never runs for it).
    CHECK(ReplayState::CopyOwnBody(false, false, false, ReplayState::kSitWantsToStand));
    CHECK_FALSE(ReplayState::CopyOwnBody(false, false, false, 0));
    CHECK_FALSE(ReplayState::CopyOwnBody(false, false, false, 3)); // sitting: riding, on its stream
    CHECK(ReplayState::CopyOwnBody(false, false, true, 2)); // getting on: the engine's flag
    CHECK(ReplayState::CopyOwnBody(true, false, false, 0));
    CHECK(ReplayState::CopyOwnBody(false, true, false, 0));
}

TEST_CASE("A pa_Kill action puts both actors in a kill move, as the engine's own test of its name", "[replay-state][pair-stream]")
{
    CHECK(ReplayState::EntersKillMove("pa_KillMove1HMWolfA"));
    CHECK(ReplayState::EntersKillMove("PA_KILLMOVEI")); // strnicmp
    CHECK_FALSE(ReplayState::EntersKillMove("pa_1HMShieldBash"));
    CHECK_FALSE(ReplayState::EntersKillMove("KillMove1HMWolfA")); // the victim's half
    CHECK_FALSE(ReplayState::EntersKillMove("pa_K"));
}

TEST_CASE("ReplayState: a copy getting onto a mount collides with nothing until seated", "[replay][passengers]")
{
    CHECK(ReplayState::GettingOnMount(true, ReplayState::kSitGettingOn));
    CHECK_FALSE(ReplayState::GettingOnMount(false, ReplayState::kSitGettingOn)); // a chair's sit
    CHECK(ReplayState::GettingOnMount(true, 0)); // linked, stepping onto its mark against the horse
    CHECK_FALSE(ReplayState::GettingOnMount(true, ReplayState::kSitSeated));
    CHECK_FALSE(ReplayState::GettingOnMount(true, ReplayState::kSitWantsToStand));
    CHECK_FALSE(ReplayState::GettingOnMount(false, 0));
}

TEST_CASE("ReplayState: a copy seated on a mount takes the engine's position writes", "[replay][passengers]")
{
    CHECK(ReplayState::CopyTakesEnginePlace(true, false, 0));                         // stepped: its controller's place
    CHECK(ReplayState::CopyTakesEnginePlace(false, true, ReplayState::kSitSeated));   // its seat's sync controller
    CHECK_FALSE(ReplayState::CopyTakesEnginePlace(false, false, 0));                  // placed by the sync alone
    CHECK_FALSE(ReplayState::CopyTakesEnginePlace(false, true, ReplayState::kSitGettingOn)); // its clip, not its seat
    CHECK_FALSE(ReplayState::CopyTakesEnginePlace(false, false, ReplayState::kSitSeated));  // a chair: no mount
}

TEST_CASE("A copy's bodies take its owner's layer only while they are not its own ragdoll's", "[replay-state][copy-ragdoll]")
{
    CHECK(ReplayState::TakesOwnerBodies(false, 0, false, false));
    CHECK_FALSE(ReplayState::TakesOwnerBodies(true, 0, false, false));
    CHECK_FALSE(ReplayState::TakesOwnerBodies(false, 6, false, false)); // getting up, not lying (37491): limbs simulated
    CHECK_FALSE(ReplayState::TakesOwnerBodies(false, 0, true, false));  // a kill move's victim: its graph's ragdoll
    CHECK_FALSE(ReplayState::TakesOwnerBodies(false, 0, false, true));  // dead, or out of it at its blow, held for its owner's death
}

TEST_CASE("A copy takes its half of a pair this game plays, and no other action of its own", "[copies][replay-state][kill-move]")
{
    using namespace ReplayState;
    CHECK_FALSE(CopyTakesAction(false, false, false));
    CHECK(CopyTakesAction(true, false, false));
    CHECK(CopyTakesAction(false, true, false));
    CHECK(CopyTakesAction(false, false, true)); // a taken NPC's half, both copies here
}

TEST_CASE("A copy's counted kill runs only in a kill move this game holds the hold of", "[animation][kill-move]")
{
    // Skyrim: KillImpl 37896 under a deferred kill only counts (38617: MiddleHigh +0x2F8 from 1 up).
    CHECK(ReplayState::ClipKills(true, 2));
    CHECK_FALSE(ReplayState::ClipKills(true, 1));  // held, nothing counted: the clip's kill has not come
    CHECK_FALSE(ReplayState::ClipKills(true, 0));
    CHECK_FALSE(ReplayState::ClipKills(false, 2)); // no hold: it dies with its owner
}
