// HostBodies: the host arbitrates who simulates each body, after Fiedler (docs/design/physics-authority-plan.md).
#include "session.h"
#include <Structs/RagdollPart.h>

namespace
{
const BodyKey kLadle{.Object = GameId(0, 0x0001A0F3)};
const BodyKey kBucket{.Object = GameId(0, 0x0001A0F4)};

// A guest's state of the ladle, from its BodyAuthority's numbers.
BodyStatesRequest StateOf(uint64_t aTick, float aX, uint16_t aAuthSeq, uint16_t aHoldSeq = 0, bool aHeld = false, bool aAtRest = false,
                          const BodyKey& acKey = kLadle)
{
    BodyStatesRequest request;
    request.Tick = aTick;
    request.States = {{.Frame = {.Key = acKey, .Position = {aX, 0.f, 100.f}, .LinearVelocity = {aAtRest ? 0.f : 50.f, 0.f, 0.f}},
                       .Author = BodyAuthor::kYou, .AuthSeq = aAuthSeq, .HoldSeq = aHoldSeq, .Held = aHeld, .AtRest = aAtRest}};
    return request;
}

// The newest state of that body a game got, if any.
std::optional<BodyState> LastTo(const Session& acSession, ConnectionId_t aGame, const BodyKey& acKey = kLadle)
{
    std::optional<BodyState> last;
    for (const auto* pStates : acSession.SentTo<NotifyBodyStates>(aGame))
        for (const auto& cState : pStates->States)
            if (cState.Frame.Key == acKey)
                last = cState;
    return last;
}
} // namespace

TEST_CASE("Physics: a guest's player holds a body, its alone: every other game gets the holder's states", "[HostAuthority][Physics]")
{
    Session session;
    session.Receive(kPeer, StateOf(1000, 10.f, 0, 1, true));
    session.Frame(1016);
    THEN("the host's game and the other guest get it held by another; the holder gets none back")
    {
        for (const auto cGame : {kHost, kOtherPeer})
        {
            const auto cState = LastTo(session, cGame);
            REQUIRE(cState);
            CHECK(cState->Held);
            CHECK(cState->Author == BodyAuthor::kOther);
            CHECK(cState->Frame.Position.x == Approx(10.f).margin(0.05f));
        }
        CHECK_FALSE(LastTo(session, kPeer));
    }
    THEN("another guest's state of it does not stand, whatever its numbers")
    {
        session.Outbox.clear();
        session.Receive(kOtherPeer, StateOf(1100, 40.f, 9, 0));
        session.Receive(kOtherPeer, StateOf(1110, 40.f, 0, 5, true));
        session.Frame(1600);
        const auto cState = LastTo(session, kHost);
        REQUIRE(cState);
        CHECK(cState->Frame.Position.x == Approx(10.f).margin(0.05f));
    }
}

TEST_CASE("Physics: the host's player holds a body: each guest gets it held, the others free and nobody's", "[HostAuthority][Physics]")
{
    Session session;
    session.Moving.Awake = {{.Key = kLadle, .Position = {100.f, 0.f, 0.f}, .LinearVelocity = {300.f, 0.f, 0.f}},
                            {.Key = kBucket, .Position = {120.f, 0.f, 0.f}, .LinearVelocity = {300.f, 0.f, 0.f}}};
    session.Moving.Held = {kLadle};
    session.Frame(1000);
    for (const auto cGuest : {kPeer, kOtherPeer})
    {
        const auto cHeld = LastTo(session, cGuest, kLadle);
        const auto cFree = LastTo(session, cGuest, kBucket);
        REQUIRE(cHeld);
        REQUIRE(cFree);
        CHECK(cHeld->Held);
        CHECK(cHeld->Author == BodyAuthor::kOther);
        CHECK_FALSE(cFree->Held);
        CHECK(cFree->Author == BodyAuthor::kNone);
    }
    THEN("the host's game gets no state of what it simulates itself") CHECK(session.SentTo<NotifyBodyStates>(kHost).empty());
}

TEST_CASE("Physics: a guest's let go stays its until it rests; a later touch by another takes it (the last toucher)", "[HostAuthority][Physics]")
{
    Session session;
    session.Receive(kPeer, StateOf(1000, 10.f, 0, 1, true));
    session.Receive(kPeer, StateOf(1100, 15.f, 0, 1, false));
    session.Frame(1116);
    REQUIRE(LastTo(session, kHost));
    CHECK_FALSE(LastTo(session, kHost)->Held);
    CHECK(LastTo(session, kHost)->Author == BodyAuthor::kOther);
    THEN("another guest touching it takes it by a newer number")
    {
        session.Outbox.clear();
        session.Receive(kOtherPeer, StateOf(1200, 30.f, 1, 1));
        session.Frame(1216);
        REQUIRE(LastTo(session, kPeer));
        CHECK(LastTo(session, kPeer)->Author == BodyAuthor::kOther);
        CHECK(LastTo(session, kPeer)->Frame.Position.x == Approx(30.f).margin(0.05f));
        THEN("the first guest's older states no longer stand")
        {
            session.Outbox.clear();
            session.Receive(kPeer, StateOf(1220, 99.f, 0, 1));
            session.Frame(1800);
            CHECK(LastTo(session, kHost)->Frame.Position.x == Approx(30.f).margin(1.f));
        }
    }
}

TEST_CASE("Physics: two guests touching one body at once: the first heard keeps it, the other is told it is another's", "[HostAuthority][Physics]")
{
    Session session;
    session.Receive(kPeer, StateOf(1000, 10.f, 1));
    session.Receive(kOtherPeer, StateOf(1000, 12.f, 1));
    session.Frame(1016);
    REQUIRE(LastTo(session, kOtherPeer));
    CHECK(LastTo(session, kOtherPeer)->Author == BodyAuthor::kOther);
    CHECK(LastTo(session, kOtherPeer)->AuthSeq == 1);
    CHECK(LastTo(session, kOtherPeer)->Frame.Position.x == Approx(10.f).margin(0.05f));
}

TEST_CASE("Physics: a guest's rest gives the body back to nobody: the host's game puts it, the mover hears it confirmed", "[HostAuthority][Physics]")
{
    Session session;
    session.Receive(kPeer, StateOf(1000, 10.f, 1));
    session.Frame(1016);
    session.Outbox.clear();
    session.Receive(kPeer, StateOf(1300, 20.f, 2, 0, false, true));
    session.Frame(1316);
    for (const auto cGame : {kHost, kPeer, kOtherPeer})
    {
        const auto cState = LastTo(session, cGame);
        REQUIRE(cState);
        CHECK(cState->AtRest);
        CHECK(cState->Author == BodyAuthor::kNone);
        CHECK(cState->AuthSeq == 2);
        CHECK(cState->Frame.Position.x == 20.f);
    }
    THEN("the host's game putting it there (awake a step, then at rest within the send limits) is not its own move")
    {
        session.Outbox.clear();
        session.Moving.Awake = {{.Key = kLadle, .Position = {20.5f, 0.f, 100.f}, .LinearVelocity = {1.f, 0.f, 0.f}}};
        session.Frame(1332);
        session.Moving.Rested = {{.Key = kLadle, .Position = {20.6f, 0.f, 100.f}}};
        session.Frame(1348);
        for (const auto* pStates : session.SentTo<NotifyBodyStates>(kPeer))
            for (const auto& cState : pStates->States)
                CHECK((cState.AtRest && cState.Frame.Position.x == 20.f));
        THEN("the host's game gets that same rest at most (repeats of a change, a lost one's repair)")
            if (const auto cState = LastTo(session, kHost))
                CHECK(cState->Frame.Position.x == 20.f);
    }
    THEN("the resting body comes round again on the stream")
    {
        session.Outbox.clear();
        session.Frame(1316 + BodyTolerances::kRestRefreshMs + 100);
        CHECK(LastTo(session, kOtherPeer));
    }
}

TEST_CASE("Physics: a guest's rest the host's game read still before it got it goes to the host's game all the same", "[HostAuthority][Physics][guest-rest]")
{
    // guest-push-like-vanilla, 2026-11-23: without it the host's game steered the ladle to the last state for 2 s.
    Session session;
    session.Receive(kPeer, StateOf(1000, 10.f, 1));
    session.Frame(1016);
    session.Outbox.clear();
    session.Receive(kPeer, StateOf(1300, 20.f, 2, 0, false, true));
    const float cWhere = GENERATE(20.6f, 15.f); // on it, or short of it (shown behind)
    session.Moving.Rested = {{.Key = kLadle, .Position = {cWhere, 0.f, 100.f}}};
    session.Frame(1316);
    REQUIRE(LastTo(session, kHost));
    CHECK(LastTo(session, kHost)->AtRest);
    CHECK(LastTo(session, kHost)->Frame.Position.x == 20.f);
    CHECK(LastTo(session, kPeer)->Frame.Position.x == 20.f);
}

TEST_CASE("Physics: the host's game placing a body, or its player touching it, ends a guest's rest being put there", "[HostAuthority][Physics][guest-rest]")
{
    Session session;
    session.Receive(kPeer, StateOf(1000, 10.f, 1));
    session.Frame(1016);
    session.Receive(kPeer, StateOf(1300, 20.f, 2, 0, false, true));
    session.Frame(1316);
    REQUIRE(session.Ended.empty());
    SECTION("placed")
    {
        session.Bodies = {{.Key = kLadle, .Position = {500.f, 0.f, 0.f}}};
        session.Placed = {{kLadle.Object, {500.f, 0.f, 0.f}}};
    }
    SECTION("touched")
    {
        session.Touches = {kLadle};
        session.Moving.Awake = {{.Key = kLadle, .Position = {24.f, 0.f, 100.f}, .LinearVelocity = {80.f, 0.f, 0.f}}};
    }
    session.Outbox.clear();
    session.Frame(1332);
    CHECK(session.Ended == std::vector{kLadle});
    REQUIRE(LastTo(session, kPeer));
    CHECK(LastTo(session, kPeer)->Frame.Position.x > 23.f);
}

TEST_CASE("Physics: a guest's rest stamped ahead of the host's clock still goes to the host's game", "[HostAuthority][Physics][guest-rest]")
{
    Session session;
    session.Receive(kPeer, StateOf(1000, 10.f, 1));
    session.Frame(1016);
    session.Outbox.clear();
    session.Receive(kPeer, StateOf(1033, 20.f, 2, 0, false, true));
    session.Frame(1032);
    REQUIRE(LastTo(session, kHost));
    CHECK(LastTo(session, kHost)->AtRest);
}

TEST_CASE("Physics: the host's game placing a sleeping body a little off, or turning it, goes to every guest", "[HostAuthority][Physics][placed]")
{
    Session session;
    session.Moving.Rested = {{.Key = kLadle, .Position = {10.f, 0.f, 100.f}}};
    session.Frame(1000);
    session.Outbox.clear();
    BodyPose now{.Key = kLadle, .Position = {10.f, 0.f, 100.f}};
    SECTION("moved 8 units") now.Position.x = 18.f;
    SECTION("turned in place") now.Rotation = glm::angleAxis(0.5f, glm::vec3(0.f, 0.f, 1.f));
    session.Bodies = {now};
    session.Placed = {{kLadle.Object, now.Position}};
    session.Frame(1016);
    REQUIRE(LastTo(session, kPeer));
    CHECK(LastTo(session, kPeer)->Placed);
    CHECK(LastTo(session, kPeer)->Frame.Position == now.Position);
    CHECK(std::abs(glm::dot(LastTo(session, kPeer)->Frame.Rotation, now.Rotation)) > 0.9999f);
}

TEST_CASE("Physics: a moving body the host's game no longer reads is read where it is, at rest, or forgotten", "[HostAuthority][Physics]")
{
    // Streamed on stale, every game dropped it as lost on arrival.
    Session session;
    session.Moving.Awake = {{.Key = kLadle, .Position = {10.f, 0.f, 100.f}, .LinearVelocity = {50.f, 0.f, 0.f}}};
    session.Frame(1000);
    session.Outbox.clear();
    SECTION("still there")
    {
        session.Bodies = {{.Key = kLadle, .Position = {30.f, 0.f, 100.f}}};
        session.Frame(3100);
        REQUIRE(LastTo(session, kPeer));
        CHECK(LastTo(session, kPeer)->AtRest);
        CHECK(LastTo(session, kPeer)->Frame.Position.x == 30.f);
    }
    SECTION("gone")
    {
        session.Frame(3100);
        CHECK_FALSE(LastTo(session, kPeer));
    }
}

TEST_CASE("Physics: an authority gone silent, or gone, gives its bodies back where they are", "[HostAuthority][Physics]")
{
    Session session;
    session.Receive(kPeer, StateOf(1000, 10.f, 0, 1, true));
    session.Frame(1016);
    THEN("one long frame is not silence")
    {
        session.Frame(1016 + BodyTolerances::kSilentMs + 1);
        CHECK(session.Ended.empty());
    }
    for (uint32_t i = 1; i <= HostBodies::kQuietUpdates + 1; ++i)
        session.Frame(1016 + BodyTolerances::kSilentMs + i);
    CHECK(session.Ended == std::vector{kLadle});
    REQUIRE(LastTo(session, kOtherPeer));
    CHECK(LastTo(session, kOtherPeer)->Author == BodyAuthor::kNone);
    CHECK_FALSE(LastTo(session, kOtherPeer)->Held);

    Session leaving;
    leaving.Receive(kPeer, StateOf(1000, 10.f, 1));
    leaving.Frame(1016);
    leaving.Leave(kPeer);
    CHECK(leaving.Ended == std::vector{kLadle});
}

TEST_CASE("Physics: a body a guest's physics moved that the host never sent: the host's state of it goes to that guest", "[HostAuthority][Physics]")
{
    Session session;
    session.Bodies = {{.Key = kLadle, .Position = {10.f, 20.f, 30.f}}};
    BodyStatesRequest hint;
    hint.Tick = 1000;
    hint.States = {{.Frame = {.Key = kLadle, .Position = {400.f, 20.f, 0.f}}, .Author = BodyAuthor::kNone, .AtRest = true},
                   {.Frame = {.Key = {.Object = GameId(0, 0x1234)}}, .Author = BodyAuthor::kNone, .AtRest = true}};
    session.Receive(kPeer, hint);
    session.Frame(1016);
    const auto cState = LastTo(session, kPeer);
    REQUIRE(cState);
    CHECK(cState->AtRest);
    CHECK(cState->Author == BodyAuthor::kNone);
    CHECK(cState->Frame.Position == glm::vec3(10.f, 20.f, 30.f));
    CHECK_FALSE(LastTo(session, kPeer, {.Object = GameId(0, 0x1234)}));
}

TEST_CASE("Physics: a guest gets the moving states of the bodies near its character, every guest the resting ones", "[HostAuthority][Physics]")
{
    Session session;
    session.PlayerPositions[session.PlayerId(kPeer)] = {0.f, 0.f, 0.f};
    session.PlayerPositions[session.PlayerId(kOtherPeer)] = {20000.f, 0.f, 0.f};
    session.Moving.Awake = {{.Key = kLadle, .Position = {100.f, 0.f, 0.f}, .LinearVelocity = {300.f, 0.f, 0.f}},
                            {.Key = kBucket, .Position = {19900.f, 0.f, 0.f}, .LinearVelocity = {300.f, 0.f, 0.f}}};
    session.Frame(1000);
    CHECK(LastTo(session, kPeer, kLadle));
    CHECK_FALSE(LastTo(session, kPeer, kBucket));
    CHECK(LastTo(session, kOtherPeer, kBucket));
    CHECK_FALSE(LastTo(session, kOtherPeer, kLadle));

    session.Outbox.clear();
    session.Moving.Rested = {{.Key = kLadle, .Position = {400.f, 0.f, 0.f}}};
    session.Frame(1100);
    CHECK(LastTo(session, kPeer, kLadle)->AtRest);
    CHECK(LastTo(session, kOtherPeer, kLadle)->AtRest);
}

TEST_CASE("Physics: a guest's own ragdoll goes to every other game; another's ragdoll from it does not", "[HostAuthority][Physics]")
{
    Session session;
    const BodyKey cOwn{.Actor = session.Character(kPeer), .Index = 2};
    const BodyKey cOther{.Actor = session.Character(kOtherPeer), .Index = 2};
    BodyStatesRequest states;
    states.Tick = 1000;
    states.States = {{.Frame = {.Key = cOwn, .Position = {5.f, 0.f, 80.f}}, .Author = BodyAuthor::kYou, .AuthSeq = 1},
                     {.Frame = {.Key = cOther, .Position = {9.f, 0.f, 80.f}}, .Author = BodyAuthor::kYou, .AuthSeq = 1}};
    session.Receive(kPeer, states);
    session.Frame(1016);
    for (const auto cGame : {kHost, kOtherPeer})
    {
        CHECK(LastTo(session, cGame, cOwn));
        CHECK_FALSE(LastTo(session, cGame, cOther));
    }
    CHECK_FALSE(LastTo(session, kPeer, cOwn));
}

TEST_CASE("Physics: a host NPC's corpse a guest's player grabs is that guest's; a living NPC's ragdoll is not", "[HostAuthority][Physics][corpse-drag]")
{
    Session session;
    const uint32_t cNpc = session.Character(kHost);
    const BodyKey cBody{.Actor = cNpc, .Index = 0};
    session.Receive(kPeer, StateOf(1000, 5.f, 0, 1, true, false, cBody));
    session.Frame(1016);
    CHECK_FALSE(LastTo(session, kHost, cBody));
    session.Dead.insert(cNpc);
    session.Receive(kPeer, StateOf(1100, 6.f, 0, 1, true, false, cBody));
    session.Frame(1116);
    REQUIRE(LastTo(session, kHost, cBody));
    CHECK(LastTo(session, kHost, cBody)->Held);
}

TEST_CASE("Physics: a dead player's body is anyone's to drag; the host takes a guest's only while its player moves it", "[HostAuthority][Physics][corpse-drag]")
{
    Session session;
    const uint32_t cGuest = session.Character(kOtherPeer);
    const BodyKey cBody{.Actor = cGuest, .Index = 0};
    // Living: another guest's grab of it does not stand.
    session.Receive(kPeer, StateOf(1000, 5.f, 0, 1, true, false, cBody));
    session.Frame(1016);
    CHECK_FALSE(LastTo(session, kOtherPeer, cBody));
    session.Dead.insert(cGuest);
    session.Receive(kPeer, StateOf(1100, 6.f, 0, 1, true, false, cBody));
    session.Frame(1116);
    REQUIRE(LastTo(session, kOtherPeer, cBody));
    CHECK(LastTo(session, kOtherPeer, cBody)->Author == BodyAuthor::kOther);
    CHECK(LastTo(session, kHost, cBody));

    Session hosting;
    const uint32_t cDead = hosting.Character(kPeer);
    const BodyKey cCopy{.Actor = cDead, .Index = 0};
    hosting.Dead.insert(cDead);
    // The host's game reads its copy's ragdoll awake (its owner's frames move it): not the host's to send.
    hosting.Moving.Awake = {{.Key = cCopy, .Position = {10.f, 0.f, 0.f}}};
    hosting.Frame(1000);
    CHECK_FALSE(LastTo(hosting, kPeer, cCopy));
    // The host's player holds it: its owner's playback on the copy ends, the owner gets the host's frames, then its rest.
    hosting.Moving.Awake = {{.Key = cCopy, .Position = {40.f, 0.f, 0.f}}};
    hosting.Moving.Held = {cCopy};
    hosting.Frame(1100);
    CHECK(hosting.Ended == std::vector{cCopy});
    REQUIRE(LastTo(hosting, kPeer, cCopy));
    CHECK(LastTo(hosting, kPeer, cCopy)->Held);
    CHECK(LastTo(hosting, kPeer, cCopy)->Author == BodyAuthor::kOther);
    hosting.Moving.Rested = {{.Key = cCopy, .Position = {160.f, 0.f, 0.f}}};
    hosting.Frame(1200);
    hosting.Frame(1300);
    REQUIRE(LastTo(hosting, kPeer, cCopy));
    CHECK(LastTo(hosting, kPeer, cCopy)->AtRest);
    CHECK(LastTo(hosting, kPeer, cCopy)->Frame.Position.x == Approx(160.f));
}

TEST_CASE("Physics: the host's game placing a body a guest moves takes it back by a newer number; a held one stays", "[HostAuthority][Physics]")
{
    Session session;
    session.Bodies = {{.Key = kLadle, .Position = {500.f, 0.f, 0.f}}};
    session.Receive(kPeer, StateOf(1000, 10.f, 1));
    session.Frame(1016);
    session.Outbox.clear();
    session.Placed = {{kLadle.Object, {500.f, 0.f, 0.f}}};
    session.Frame(1032);
    CHECK(session.Ended == std::vector{kLadle});
    const auto cState = LastTo(session, kPeer);
    REQUIRE(cState);
    CHECK(cState->Author == BodyAuthor::kNone);
    CHECK(cState->AtRest);
    CHECK(cState->AuthSeq == 2);
    CHECK(cState->Frame.Position.x == 500.f);
    THEN("the mover's states from before it heard do not stand")
    {
        session.Outbox.clear();
        session.Receive(kPeer, StateOf(1040, 12.f, 1));
        session.Frame(1048);
        CHECK(LastTo(session, kHost) == std::nullopt);
    }

    Session holding;
    holding.Receive(kPeer, StateOf(1000, 10.f, 0, 1, true));
    holding.Frame(1016);
    holding.Placed = {{kLadle.Object, {500.f, 0.f, 0.f}}};
    holding.Frame(1032);
    CHECK(holding.Ended.empty());
}

TEST_CASE("Physics: the host's player touching a guest's body takes it: its game simulates it again", "[HostAuthority][Physics]")
{
    Session session;
    session.Receive(kPeer, StateOf(1000, 10.f, 1));
    session.Frame(1016);
    session.Outbox.clear();
    session.Touches = {kLadle};
    session.Moving.Awake = {{.Key = kLadle, .Position = {14.f, 0.f, 100.f}, .LinearVelocity = {80.f, 0.f, 0.f}}};
    session.Frame(1032);
    CHECK(session.Ended == std::vector{kLadle});
    REQUIRE(LastTo(session, kPeer));
    CHECK(LastTo(session, kPeer)->Author == BodyAuthor::kOther);
    CHECK(LastTo(session, kPeer)->AuthSeq == 2);
    CHECK(LastTo(session, kPeer)->Frame.Position.x == Approx(14.f).margin(0.05f));
    THEN("what its body touches with nobody's claim is the host player's too")
    {
        // Paired as their AABBs meet (64648); the bucket is taken once it leaves where it lay.
        session.Contacts = {{kLadle, kBucket}};
        session.Bodies = {{.Key = kBucket, .Position = {30.f, 0.f, 100.f}}};
        session.Moving.Awake = {{.Key = kLadle, .Position = {16.f, 0.f, 100.f}, .LinearVelocity = {80.f, 0.f, 0.f}}};
        session.Frame(1048);
        CHECK(LastTo(session, kPeer, kBucket) == std::nullopt);
        session.Bodies = {{.Key = kBucket, .Position = {32.f, 0.f, 100.f}}};
        session.Moving.Awake = {{.Key = kLadle, .Position = {18.f, 0.f, 100.f}, .LinearVelocity = {80.f, 0.f, 0.f}},
                                {.Key = kBucket, .Position = {32.f, 0.f, 100.f}, .LinearVelocity = {40.f, 0.f, 0.f}}};
        session.Frame(1064);
        REQUIRE(LastTo(session, kPeer, kBucket));
        CHECK(LastTo(session, kPeer, kBucket)->Author == BodyAuthor::kOther);
        THEN("and a guest's state of it from before does not stand")
        {
            session.Outbox.clear();
            session.Receive(kPeer, StateOf(1070, 50.f, 1, 0, false, false, kBucket));
            session.Frame(1600);
            CHECK(LastTo(session, kPeer, kBucket)->Author == BodyAuthor::kOther);
        }
    }
}

TEST_CASE("Physics: a guest's ragdoll rest clears its moving rows so stale ticks are not refreshed", "[HostAuthority][Physics]")
{
    Session session;
    const uint32_t cGuest = session.Character(kPeer);
    const BodyKey cBone{.Actor = cGuest, .Index = 0};
    session.Receive(kPeer, StateOf(1000, 10.f, 1, 0, false, false, cBone));
    session.Frame(1016);
    REQUIRE(LastTo(session, kHost, cBone));

    RecordRequest rested;
    rested.Id = cGuest;
    rested.Part = {RecordKind::kRagdoll, 1, ToPartBytes(RagdollPart{.Tick = 1050, .Rests = {{.Key = cBone, .Position = {10.f, 0.f, 100.f}}}})};
    session.Receive(kPeer, rested);

    session.Outbox.clear();
    session.Frame(1016 + BodyTolerances::kRefreshMs + 50);
    CHECK_FALSE(LastTo(session, kHost, cBone));
    CHECK_FALSE(LastTo(session, kOtherPeer, cBone));

    THEN("a late owner frame at or before the rest tick is ignored")
    {
        session.Outbox.clear();
        session.Receive(kPeer, StateOf(1050, 11.f, 2, 0, false, false, cBone));
        session.Frame(1016 + BodyTolerances::kRefreshMs + 66); // the host's clock only moves on
        CHECK_FALSE(LastTo(session, kHost, cBone));
    }

    THEN("a newer owner frame arriving before an earlier rest is kept")
    {
        session.Outbox.clear();
        session.Receive(kPeer, StateOf(1100, 12.f, 2, 0, false, false, cBone));
        session.Frame(1016 + BodyTolerances::kRefreshMs + 66);
        REQUIRE(LastTo(session, kHost, cBone));

        RecordRequest olderRest;
        olderRest.Id = cGuest;
        olderRest.Part = {RecordKind::kRagdoll, 2, ToPartBytes(RagdollPart{.Tick = 1090, .Rests = {{.Key = cBone, .Position = {10.f, 0.f, 100.f}}}})};
        session.Receive(kPeer, olderRest);

        session.Outbox.clear();
        session.Frame(1016 + 2 * BodyTolerances::kRefreshMs + 116);
        REQUIRE(LastTo(session, kHost, cBone));
        CHECK(LastTo(session, kHost, cBone)->Frame.Position.x == Approx(12.f));
    }

    THEN("another guest dragging the dead guest's corpse keeps its row")
    {
        session.Dead.insert(cGuest);
        session.Receive(kOtherPeer, StateOf(1650, 20.f, 1, 1, true, false, cBone));
        session.Frame(1666);
        REQUIRE(LastTo(session, kHost, cBone));

        RecordRequest lateRest;
        lateRest.Id = cGuest;
        lateRest.Part = {RecordKind::kRagdoll, 2, ToPartBytes(RagdollPart{.Tick = 1670, .Rests = {{.Key = cBone, .Position = {10.f, 0.f, 100.f}}}})};
        session.Receive(kPeer, lateRest);

        session.Outbox.clear();
        session.Frame(1666 + BodyTolerances::kRefreshMs + 50);
        REQUIRE(LastTo(session, kHost, cBone));
        CHECK(LastTo(session, kHost, cBone)->Author == BodyAuthor::kOther);
    }

    THEN("a ragdoll record with only non-owned or object keys does not retire motion or advance the rest tick")
    {
        Session invalidSession;
        const uint32_t cActor = invalidSession.Character(kPeer);
        const uint32_t cOtherActor = invalidSession.Character(kOtherPeer);
        const BodyKey cActorBone{.Actor = cActor, .Index = 0};
        const BodyKey cForeignBone{.Actor = cOtherActor, .Index = 0};
        invalidSession.Receive(kPeer, StateOf(1000, 10.f, 1, 0, false, false, cActorBone));
        invalidSession.Frame(1016);
        REQUIRE(LastTo(invalidSession, kHost, cActorBone));

        RecordRequest invalidRest;
        invalidRest.Id = cActor;
        invalidRest.Part = {RecordKind::kRagdoll,
                            1,
                            ToPartBytes(RagdollPart{
                                .Tick = 1050,
                                .Rests = {{.Key = cForeignBone, .Position = {10.f, 0.f, 100.f}}, {.Key = kLadle, .Position = {10.f, 0.f, 100.f}}},
                            })};
        invalidSession.Receive(kPeer, invalidRest);

        invalidSession.Outbox.clear();
        invalidSession.Frame(1016 + BodyTolerances::kRefreshMs + 50);
        REQUIRE(LastTo(invalidSession, kHost, cActorBone));
        CHECK(LastTo(invalidSession, kHost, cActorBone)->Frame.Position.x == Approx(10.f));

        invalidSession.Outbox.clear();
        invalidSession.Receive(kPeer, StateOf(1050, 14.f, 2, 0, false, false, cActorBone));
        invalidSession.Frame(1016 + BodyTolerances::kRefreshMs + 66);
        REQUIRE(LastTo(invalidSession, kHost, cActorBone));
        CHECK(LastTo(invalidSession, kHost, cActorBone)->Frame.Position.x == Approx(14.f));
    }

    THEN("retiring an owner's ragdoll after another guest dragged it rejects stale drag frames while allowing new grabs and wakes")
    {
        Session corpseSession;
        const uint32_t cCorpse = corpseSession.Character(kPeer);
        const BodyKey cCorpseBone{.Actor = cCorpse, .Index = 0};
        corpseSession.Dead.insert(cCorpse);

        corpseSession.Receive(kOtherPeer, StateOf(1700, 15.f, 0, 1, true, false, cCorpseBone));
        corpseSession.Frame(1716);
        REQUIRE(LastTo(corpseSession, kHost, cCorpseBone));

        corpseSession.Receive(kOtherPeer, StateOf(1720, 16.f, 1, 1, false, true, cCorpseBone));
        corpseSession.Frame(1736);

        corpseSession.Receive(kPeer, StateOf(1740, 17.f, 2, 1, false, false, cCorpseBone));
        corpseSession.Frame(1756);

        RecordRequest settled;
        settled.Id = cCorpse;
        settled.Part = {RecordKind::kRagdoll, 1, ToPartBytes(RagdollPart{.Tick = 1750, .Rests = {{.Key = cCorpseBone, .Position = {17.f, 0.f, 100.f}}}})};
        corpseSession.Receive(kPeer, settled);

        corpseSession.Outbox.clear();
        corpseSession.Receive(kOtherPeer, StateOf(1760, 18.f, 0, 1, true, false, cCorpseBone));
        corpseSession.Frame(1776);
        CHECK_FALSE(LastTo(corpseSession, kHost, cCorpseBone));

        corpseSession.Outbox.clear();
        corpseSession.Receive(kPeer, StateOf(1800, 19.f, 3, 1, false, false, cCorpseBone));
        corpseSession.Frame(1816);
        REQUIRE(LastTo(corpseSession, kHost, cCorpseBone));
        CHECK(LastTo(corpseSession, kHost, cCorpseBone)->Frame.Position.x == Approx(19.f));

        corpseSession.Outbox.clear();
        corpseSession.Receive(kOtherPeer, StateOf(1820, 21.f, 1, 2, true, false, cCorpseBone));
        corpseSession.Frame(1836);
        REQUIRE(LastTo(corpseSession, kHost, cCorpseBone));
        CHECK(LastTo(corpseSession, kHost, cCorpseBone)->Author == BodyAuthor::kOther);
        CHECK(LastTo(corpseSession, kHost, cCorpseBone)->Frame.Position.x == Approx(21.f));
    }

    THEN("after a corpse's row retires, a late joiner's fresh grab at HoldSeq 1 stands while the prior dragger's stale frame stays refused")
    {
        Session lateSession;
        const uint32_t cHostNpc = lateSession.Character(kHost);
        const BodyKey cNpcBone{.Actor = cHostNpc, .Index = 0};
        lateSession.Dead.insert(cHostNpc);

        lateSession.Receive(kOtherPeer, StateOf(1000, 15.f, 0, 1, true, false, cNpcBone));
        lateSession.Frame(1016);
        REQUIRE(LastTo(lateSession, kHost, cNpcBone));

        lateSession.Receive(kOtherPeer, StateOf(1020, 16.f, 1, 1, false, true, cNpcBone));
        lateSession.Frame(1036);
        // Host engine puts the guest's rest; HostBodies::Read clears FromGuest and retires the row.
        lateSession.Moving.Rested = {{.Key = cNpcBone, .Position = {16.f, 0.f, 100.f}}};
        lateSession.Frame(1052);
        lateSession.Moving.Rested.clear();

        const ConnectionId_t cLatePeer = 40;
        lateSession.Join(cLatePeer, HostAuthorityTest::JoinRequest("Serana"));

        lateSession.Outbox.clear();
        lateSession.Receive(kOtherPeer, StateOf(1060, 12.f, 0, 1, true, false, cNpcBone));
        lateSession.Frame(1068);
        CHECK_FALSE(LastTo(lateSession, kHost, cNpcBone));

        // Retransmitted rest matching kOtherPeer's retired rest gets confirmed without reopening the row or leaking to kHost.
        lateSession.Outbox.clear();
        lateSession.Receive(kOtherPeer, StateOf(1065, 16.f, 1, 1, false, true, cNpcBone));
        const auto cConfirm = LastTo(lateSession, kOtherPeer, cNpcBone);
        REQUIRE(cConfirm);
        CHECK(cConfirm->Author == BodyAuthor::kNone);
        CHECK(cConfirm->AtRest);
        CHECK(cConfirm->ConfirmOnly);
        CHECK_FALSE(cConfirm->Rejected);
        CHECK(cConfirm->AuthSeq == 1);
        CHECK(cConfirm->HoldSeq == 1);
        lateSession.Frame(1069);
        CHECK_FALSE(LastTo(lateSession, kHost, cNpcBone));

        lateSession.Outbox.clear();
        lateSession.Receive(cLatePeer, StateOf(1070, 24.f, 0, 1, true, false, cNpcBone));
        lateSession.Frame(1086);
        REQUIRE(LastTo(lateSession, kHost, cNpcBone));
        CHECK(LastTo(lateSession, kHost, cNpcBone)->Author == BodyAuthor::kOther);
        CHECK(LastTo(lateSession, kHost, cNpcBone)->Held);
        CHECK(LastTo(lateSession, kHost, cNpcBone)->Frame.Position.x == Approx(24.f));
    }

    THEN("after silence unclaims and retires a guest's ragdoll before streaming, resumed frames and subsequent wakes still reclaim it")
    {
        Session silentSession;
        const uint32_t cActor = silentSession.Character(kPeer);
        const BodyKey cActorBone{.Actor = cActor, .Index = 0};
        silentSession.Receive(kPeer, StateOf(1000, 10.f, 1, 0, false, false, cActorBone));
        silentSession.Frame(1016);
        REQUIRE(LastTo(silentSession, kHost, cActorBone));

        for (int i = 1; i <= 35; ++i)
            silentSession.Frame(1016 + 100 * static_cast<uint64_t>(i));

        // Stale tick <= 1000 stays refused, while a live resumed frame (> 1000) at the same AuthSeq is accepted.
        silentSession.Outbox.clear();
        silentSession.Receive(kPeer, StateOf(1000, 11.f, 1, 0, false, false, cActorBone));
        silentSession.Frame(4550);
        CHECK_FALSE(LastTo(silentSession, kHost, cActorBone));

        silentSession.Outbox.clear();
        silentSession.Receive(kPeer, StateOf(4600, 15.f, 1, 0, false, false, cActorBone));
        silentSession.Frame(4616);
        REQUIRE(LastTo(silentSession, kHost, cActorBone));
        CHECK(LastTo(silentSession, kHost, cActorBone)->Frame.Position.x == Approx(15.f));

        silentSession.Outbox.clear();
        silentSession.Receive(kPeer, StateOf(4700, 18.f, 2, 0, false, false, cActorBone));
        silentSession.Frame(4716);
        REQUIRE(LastTo(silentSession, kHost, cActorBone));
        CHECK(LastTo(silentSession, kHost, cActorBone)->Frame.Position.x == Approx(18.f));
    }

    THEN("after a corpse dragger times out and the owner settles the ragdoll, a delayed drag rest stays refused and removal clears actor history")
    {
        Session settledSession;
        const uint32_t cActor = settledSession.Character(kPeer);
        const BodyKey cActorBone{.Actor = cActor, .Index = 0};
        settledSession.Dead.insert(cActor);

        settledSession.Receive(kOtherPeer, StateOf(1000, 15.f, 0, 1, true, false, cActorBone));
        settledSession.Frame(1016);
        REQUIRE(LastTo(settledSession, kHost, cActorBone));

        // Dragger stalls long enough to unclaim and retire without resting.
        for (int i = 1; i <= 35; ++i)
            settledSession.Frame(1016 + 100 * static_cast<uint64_t>(i));

        // Owner retakes and settles its ragdoll explicitly via RecordKind::kRagdoll.
        settledSession.Receive(kPeer, StateOf(4600, 30.f, 2, 1, false, false, cActorBone));
        settledSession.Frame(4616);
        RecordRequest settled;
        settled.Id = cActor;
        settled.Part = {RecordKind::kRagdoll, 1, ToPartBytes(RagdollPart{.Tick = 4650, .Rests = {{.Key = cActorBone, .Position = {30.f, 0.f, 100.f}}}})};
        settledSession.Receive(kPeer, settled);

        // Delayed rest from the timed-out drag (HoldSeq 1, AuthSeq 1) must not reach host playback,
        // and sends a ConfirmOnly release so the dragger stops retrying.
        settledSession.Outbox.clear();
        settledSession.Receive(kOtherPeer, StateOf(4700, 16.f, 1, 1, false, true, cActorBone));
        settledSession.Frame(4716);
        CHECK_FALSE(LastTo(settledSession, kHost, cActorBone));
        const auto cRelease = LastTo(settledSession, kOtherPeer, cActorBone);
        REQUIRE(cRelease);
        CHECK(cRelease->Author == BodyAuthor::kNone);
        CHECK(cRelease->AtRest);
        CHECK(cRelease->ConfirmOnly);
        CHECK(cRelease->Rejected);
        CHECK(cRelease->HoldSeq == 1);
        CHECK(cRelease->AuthSeq == 2);

        // A brand-new grab at HoldSeq 2 from that dragger stands.
        settledSession.Outbox.clear();
        settledSession.Receive(kOtherPeer, StateOf(4800, 22.f, 1, 2, true, false, cActorBone));
        settledSession.Frame(4816);
        REQUIRE(LastTo(settledSession, kHost, cActorBone));
        CHECK(LastTo(settledSession, kHost, cActorBone)->Held);

        // Removing a retired host NPC clears its retired floor so even the prior sender restarts cleanly if reused,
        // while keeping other actors' retired floors intact.
        Session removalSession;
        const uint32_t cRemovedNpc = removalSession.Character(kHost);
        const uint32_t cKeptNpc = removalSession.Character(kHost);
        const BodyKey cRemovedBone{.Actor = cRemovedNpc, .Index = 0};
        const BodyKey cKeptBone{.Actor = cKeptNpc, .Index = 0};
        removalSession.Dead.insert(cRemovedNpc);
        removalSession.Dead.insert(cKeptNpc);

        uint64_t hostTick = 1016; // the host's clock moves on while each corpse is dragged
        for (const BodyKey& cKey : {cRemovedBone, cKeptBone})
        {
            removalSession.Receive(kOtherPeer, StateOf(1000, 15.f, 0, 1, true, false, cKey));
            removalSession.Frame(hostTick);
            removalSession.Receive(kOtherPeer, StateOf(1020, 16.f, 1, 1, false, true, cKey));
            removalSession.Frame(hostTick + 10);
            hostTick += 20;
            removalSession.Moving.Rested.push_back({.Key = cKey, .Position = {16.f, 0.f, 100.f}});
        }
        removalSession.Frame(1052);
        removalSession.Moving.Rested.clear();

        RequestRemoveCharacter removeNpc;
        removeNpc.SessionId = cRemovedNpc;
        removalSession.Receive(kHost, removeNpc);

        removalSession.Outbox.clear();
        removalSession.Receive(kOtherPeer, StateOf(1060, 12.f, 0, 1, true, false, cKeptBone));
        removalSession.Receive(kOtherPeer, StateOf(1060, 19.f, 0, 1, true, false, cRemovedBone));
        removalSession.Frame(1076);
        CHECK_FALSE(LastTo(removalSession, kHost, cKeptBone));
        REQUIRE(LastTo(removalSession, kHost, cRemovedBone));
        CHECK(LastTo(removalSession, kHost, cRemovedBone)->Frame.Position.x == Approx(19.f));
    }

    THEN("an owner whose corpse was dragged and settled by another player can still wake via Touch without bumping HoldSeq")
    {
        Session ownerWakeSession;
        const uint32_t cActor = ownerWakeSession.Character(kPeer);
        const BodyKey cActorBone{.Actor = cActor, .Index = 0};
        ownerWakeSession.Dead.insert(cActor);

        ownerWakeSession.Receive(kPeer, StateOf(1000, 10.f, 1, 1, false, false, cActorBone));
        ownerWakeSession.Frame(1016);
        ownerWakeSession.Receive(kPeer, StateOf(1020, 11.f, 2, 1, false, true, cActorBone));
        ownerWakeSession.Frame(1036);
        RecordRequest ownerSettled;
        ownerSettled.Id = cActor;
        ownerSettled.Part = {RecordKind::kRagdoll, 1, ToPartBytes(RagdollPart{.Tick = 1050, .Rests = {{.Key = cActorBone, .Position = {11.f, 0.f, 100.f}}}})};
        ownerWakeSession.Receive(kPeer, ownerSettled);

        ownerWakeSession.Receive(kOtherPeer, StateOf(1100, 20.f, 0, 1, true, false, cActorBone));
        ownerWakeSession.Frame(1116);
        ownerWakeSession.Receive(kOtherPeer, StateOf(1120, 21.f, 1, 1, false, true, cActorBone));
        ownerWakeSession.Frame(1136);
        for (int i = 1; i <= 15; ++i)
            ownerWakeSession.Frame(1136 + 100 * static_cast<uint64_t>(i));

        ownerWakeSession.Outbox.clear();
        ownerWakeSession.Receive(kPeer, StateOf(2700, 30.f, 3, 1, false, false, cActorBone));
        ownerWakeSession.Frame(2716);
        REQUIRE(LastTo(ownerWakeSession, kHost, cActorBone));
        CHECK(LastTo(ownerWakeSession, kHost, cActorBone)->Frame.Position.x == Approx(30.f));
    }

    THEN("a timed-out drag in the release window is retired when the corpse owner settles, while an active drag is preserved")
    {
        Session releasedSession;
        const uint32_t cActor = releasedSession.Character(kPeer);
        const BodyKey cActorBone{.Actor = cActor, .Index = 0};
        releasedSession.Dead.insert(cActor);

        releasedSession.Receive(kOtherPeer, StateOf(1000, 15.f, 0, 1, true, false, cActorBone));
        releasedSession.Frame(1016);
        REQUIRE(LastTo(releasedSession, kHost, cActorBone));

        // 31 quiet updates past kSilentMs trigger Unclaim at t = 4116, leaving the row inside its 2-second release window.
        releasedSession.Outbox.clear();
        for (int i = 1; i <= 31; ++i)
            releasedSession.Frame(1016 + 100 * static_cast<uint64_t>(i));
        REQUIRE(LastTo(releasedSession, kPeer, cActorBone));
        CHECK(LastTo(releasedSession, kPeer, cActorBone)->Author == BodyAuthor::kNone);

        // Even an older owner rest (from before the drag at tick 900) marks the released drag superseded while
        // preserving the release row so kNone notices keep streaming until the 2-second window expires.
        RecordRequest olderRest;
        olderRest.Id = cActor;
        olderRest.Part = {RecordKind::kRagdoll, 1, ToPartBytes(RagdollPart{.Tick = 900, .Rests = {{.Key = cActorBone, .Position = {11.f, 0.f, 100.f}}}})};
        releasedSession.Receive(kPeer, olderRest);

        releasedSession.Outbox.clear();
        for (int i = 0; i <= 10; ++i)
            releasedSession.Frame(4260 + 100 * static_cast<uint64_t>(i));
        REQUIRE(LastTo(releasedSession, kPeer, cActorBone));
        CHECK(LastTo(releasedSession, kPeer, cActorBone)->Author == BodyAuthor::kNone);

        // Delayed moving frame and delayed rest at HoldSeq 1 from the timed-out dragger are refused and answered with
        // ConfirmOnly + Rejected both during the release window and after it expires.
        releasedSession.Outbox.clear();
        releasedSession.Receive(kOtherPeer, StateOf(5300, 17.f, 1, 1, false, false, cActorBone));
        releasedSession.Frame(5316);
        CHECK_FALSE(LastTo(releasedSession, kHost, cActorBone));
        auto cAck = LastTo(releasedSession, kOtherPeer, cActorBone);
        REQUIRE(cAck);
        CHECK(cAck->ConfirmOnly);
        CHECK(cAck->Rejected);
        CHECK(cAck->HoldSeq == 1);

        // Advance past the 2-second release window (4116 + 2000 = 6116); delayed rest still stays refused and rejected.
        for (int i = 1; i <= 10; ++i)
            releasedSession.Frame(5316 + 100 * static_cast<uint64_t>(i));
        releasedSession.Outbox.clear();
        releasedSession.Receive(kOtherPeer, StateOf(6400, 18.f, 1, 1, false, true, cActorBone));
        releasedSession.Frame(6416);
        CHECK_FALSE(LastTo(releasedSession, kHost, cActorBone));
        cAck = LastTo(releasedSession, kOtherPeer, cActorBone);
        REQUIRE(cAck);
        CHECK(cAck->ConfirmOnly);
        CHECK(cAck->Rejected);
        CHECK(cAck->HoldSeq == 1);

        // An active drag (HoldSeq 2) is preserved when the owner declares a ragdoll rest.
        releasedSession.Outbox.clear();
        releasedSession.Receive(kOtherPeer, StateOf(6500, 25.f, 0, 2, true, false, cActorBone));
        releasedSession.Frame(6516);
        REQUIRE(LastTo(releasedSession, kHost, cActorBone));
        CHECK(LastTo(releasedSession, kHost, cActorBone)->Held);

        RecordRequest lateRest;
        lateRest.Id = cActor;
        lateRest.Part = {RecordKind::kRagdoll, 2, ToPartBytes(RagdollPart{.Tick = 6550, .Rests = {{.Key = cActorBone, .Position = {11.f, 0.f, 100.f}}}})};
        releasedSession.Receive(kPeer, lateRest);

        releasedSession.Outbox.clear();
        releasedSession.Receive(kOtherPeer, StateOf(6600, 28.f, 1, 2, true, false, cActorBone));
        releasedSession.Frame(6616);
        REQUIRE(LastTo(releasedSession, kHost, cActorBone));
        CHECK(LastTo(releasedSession, kHost, cActorBone)->Frame.Position.x == Approx(28.f));
    }

    THEN("a superseded sender's retried rest still receives ConfirmOnly while a replacement row at a lower HoldSeq is active")
    {
        Session supersededRowSession;
        const uint32_t cHostNpc = supersededRowSession.Character(kHost);
        const BodyKey cNpcBone{.Actor = cHostNpc, .Index = 0};
        supersededRowSession.Dead.insert(cHostNpc);

        supersededRowSession.Receive(kOtherPeer, StateOf(1000, 15.f, 0, 2, true, false, cNpcBone));
        supersededRowSession.Frame(1016);
        supersededRowSession.Receive(kOtherPeer, StateOf(1020, 16.f, 1, 2, false, true, cNpcBone));
        supersededRowSession.Frame(1036);
        supersededRowSession.Moving.Rested = {{.Key = cNpcBone, .Position = {16.f, 0.f, 100.f}}};
        supersededRowSession.Frame(1052);
        supersededRowSession.Moving.Rested.clear();

        const ConnectionId_t cLatePeer = 40;
        supersededRowSession.Join(cLatePeer, HostAuthorityTest::JoinRequest("Serana"));
        supersededRowSession.Receive(cLatePeer, StateOf(1070, 24.f, 0, 1, true, false, cNpcBone));
        supersededRowSession.Frame(1086);
        REQUIRE(LastTo(supersededRowSession, kHost, cNpcBone));
        CHECK(LastTo(supersededRowSession, kHost, cNpcBone)->Frame.Position.x == Approx(24.f));

        supersededRowSession.Outbox.clear();
        supersededRowSession.Receive(kOtherPeer, StateOf(1090, 16.f, 1, 2, false, true, cNpcBone));
        const auto cConfirm = LastTo(supersededRowSession, kOtherPeer, cNpcBone);
        REQUIRE(cConfirm);
        CHECK(cConfirm->Author == BodyAuthor::kNone);
        CHECK(cConfirm->AtRest);
        CHECK(cConfirm->ConfirmOnly);
        CHECK(cConfirm->Rejected);
        CHECK(cConfirm->HoldSeq == 2);
        CHECK(cConfirm->AuthSeq == 2);

        supersededRowSession.Receive(cLatePeer, StateOf(1095, 25.f, 1, 1, true, false, cNpcBone));
        supersededRowSession.Frame(1110);
        REQUIRE(LastTo(supersededRowSession, kHost, cNpcBone));
        CHECK(LastTo(supersededRowSession, kHost, cNpcBone)->Frame.Position.x == Approx(25.f));
    }

    THEN("a drag claim refused against a higher HoldSeq cannot reopen the ragdoll after the owner settles, while a fresh grab stands")
    {
        Session refusedDragSession;
        const uint32_t cActor = refusedDragSession.Character(kPeer);
        const BodyKey cActorBone{.Actor = cActor, .Index = 0};
        refusedDragSession.Dead.insert(cActor);

        refusedDragSession.Receive(kPeer, StateOf(1000, 10.f, 1, 2, false, false, cActorBone));
        refusedDragSession.Frame(1016);

        refusedDragSession.Outbox.clear();
        refusedDragSession.Receive(kOtherPeer, StateOf(1020, 12.f, 0, 1, true, false, cActorBone));
        auto cAck = LastTo(refusedDragSession, kOtherPeer, cActorBone);
        REQUIRE(cAck);
        CHECK(cAck->ConfirmOnly);
        CHECK(cAck->Rejected);
        CHECK(cAck->HoldSeq == 1);
        refusedDragSession.Frame(1036);
        REQUIRE(LastTo(refusedDragSession, kHost, cActorBone));
        CHECK(LastTo(refusedDragSession, kHost, cActorBone)->Frame.Position.x == Approx(10.f));

        RecordRequest ownerSettled;
        ownerSettled.Id = cActor;
        ownerSettled.Part = {RecordKind::kRagdoll, 1, ToPartBytes(RagdollPart{.Tick = 1050, .Rests = {{.Key = cActorBone, .Position = {10.f, 0.f, 100.f}}}})};
        refusedDragSession.Receive(kPeer, ownerSettled);

        refusedDragSession.Outbox.clear();
        refusedDragSession.Receive(kOtherPeer, StateOf(1060, 12.f, 0, 1, true, false, cActorBone));
        refusedDragSession.Frame(1076);
        CHECK_FALSE(LastTo(refusedDragSession, kHost, cActorBone));
        cAck = LastTo(refusedDragSession, kOtherPeer, cActorBone);
        REQUIRE(cAck);
        CHECK(cAck->ConfirmOnly);
        CHECK(cAck->Rejected);
        CHECK(cAck->HoldSeq == 1);

        refusedDragSession.Outbox.clear();
        refusedDragSession.Receive(kOtherPeer, StateOf(1080, 13.f, 1, 1, false, true, cActorBone));
        refusedDragSession.Frame(1096);
        CHECK_FALSE(LastTo(refusedDragSession, kHost, cActorBone));
        cAck = LastTo(refusedDragSession, kOtherPeer, cActorBone);
        REQUIRE(cAck);
        CHECK(cAck->ConfirmOnly);
        CHECK(cAck->Rejected);
        CHECK(cAck->HoldSeq == 1);

        refusedDragSession.Outbox.clear();
        refusedDragSession.Receive(kOtherPeer, StateOf(1100, 22.f, 1, 2, true, false, cActorBone));
        refusedDragSession.Frame(1116);
        REQUIRE(LastTo(refusedDragSession, kHost, cActorBone));
        CHECK(LastTo(refusedDragSession, kHost, cActorBone)->Held);
        CHECK(LastTo(refusedDragSession, kHost, cActorBone)->Frame.Position.x == Approx(22.f));
    }
}
