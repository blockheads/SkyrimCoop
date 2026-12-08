// Cutscenes for the whole party across games (docs/design/cutscenes.md): a world script's controls reach every game,
// and a leaver's cutscene gives back what it held.
#include "Fixtures.h"
#include <characters/CopyAiStateEvent.h>
#include <core/FormIdComponent.h>
#include <core/LocalComponent.h>
#include <core/PlayerComponent.h>
#include <core/RemoteComponent.h>
#include <scripts/ScriptTags.h>

using namespace PartyRules;

namespace
{
// aHolder holds none of the controls: leaving would give nothing back (on a copy).
bool HoldsNothing(PartyRules::ControlHolds aHolds, uint32_t aHolder)
{
    return aHolds.Leave(aHolder).empty();
}
} // namespace

SCENARIO("Another guest's AI state cannot interrupt the host's scene", "[cutscene][scene]")
{
    Party party(2);
    World& host = party.Host();
    World& guest = party.Guest();
    const auto cPlayerId = [](World& aGame) {
        for (const entt::entity cEntity : aGame.view<LocalComponent, FormIdComponent>())
            if (aGame.get<FormIdComponent>(cEntity).Id == FakeEngine::kPlayer)
                return aGame.get<LocalComponent>(cEntity).Id;
        return uint32_t{};
    };
    const uint32_t cHost = cPlayerId(host);
    const uint32_t cOtherGuest = cPlayerId(party.Guest(1));
    REQUIRE(cHost);
    REQUIRE(cOtherGuest);
    party.Until([&] {
        const auto cPresent = [&](uint32_t aId) {
            return std::ranges::any_of(guest.view<RemoteComponent, PlayerComponent>(), [&](entt::entity aEntity) {
                return guest.get<RemoteComponent>(aEntity).Id == aId;
            });
        };
        return cPresent(cHost) && cPresent(cOtherGuest);
    }, "the host's and other guest's player copies are present");
    party.As(guest, [&] {
        CopyAiStateEvent state;
        state.SessionId = cOtherGuest;
        state.State.Scene = GameId(0, 0x1234);
        state.State.Package = GameId(0, 0x5678);
        guest.GetDispatcher().trigger(state);
        CHECK_FALSE(Party::Engine(guest).AiDriven);

        state.SessionId = cHost;
        guest.GetDispatcher().trigger(state);
        REQUIRE(Party::Engine(guest).AiDriven);
        CHECK(Party::Engine(guest).ScenePackage == 0x5678);

        state.SessionId = cOtherGuest;
        state.State = {};
        guest.GetDispatcher().trigger(state);
        CHECK(Party::Engine(guest).AiDriven);

        state.SessionId = cHost;
        guest.GetDispatcher().trigger(state);
        CHECK_FALSE(Party::Engine(guest).AiDriven);
    });
}

SCENARIO("A world script on the guest takes everyone's controls; the guest leaves; the host gets them back",
         "[cutscene]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();

    INFO("a world script on the guest takes the controls");
    {
        party.WorldScript(guest, DisablePlayerControls());
        party.Until([&] { return !Party::Engine(host).Has(kMovement); }, "the host's movement is taken");

        INFO("both games' movement and fighting are taken, held by the guest's game on the host");
        {
            CHECK(!Party::Engine(guest).Has(kMovement | kFighting));
            CHECK(!Party::Engine(host).Has(kFighting));
            CHECK(HoldsNothing(Party::Engine(host).Holds, kThisGame));
            CHECK(Party::Engine(host).Holds.Held() ==
                  0x541); // movement and jumping, fighting, menus: as Skyrim takes them
        }

        INFO("the guest leaves mid-cutscene");
        {
            party.Leave(guest);
            party.Until([&] { return Party::Engine(host).Has(kMovement | kFighting | kMainFour); },
                        "the host's controls come back");

            INFO("nothing is held on the host"); CHECK(Party::Engine(host).Holds.Held() == 0);
        }
    }
}

SCENARIO("A world script on the host takes everyone's controls; the guest leaves and gets its own back", "[cutscene]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();

    party.WorldScript(host, DisablePlayerControls());
    party.Until([&] { return !Party::Engine(guest).Has(kMovement); }, "the guest's movement is taken");

    INFO("the guest leaves");
    {
        party.Leave(guest);
        party.Until([&] { return Party::Engine(guest).Has(kMovement | kFighting); }, "the guest's controls come back");

        INFO("the host's cutscene still holds the host's"); CHECK(!Party::Engine(host).Has(kMovement));
        INFO("the host's script gives them back");
        {
            party.WorldScript(host, EnablePlayerControls());
            INFO("the host's come back"); CHECK(Party::Engine(host).Has(kMovement | kFighting));
        }
    }
}

SCENARIO("Two cutscenes at once: the first to end gives back only its own", "[cutscene]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();

    party.WorldScript(host, DisablePlayerControls());
    party.WorldScript(guest, DisablePlayerControls(true, false, false, false, true));
    party.Until([&] { return !Party::Engine(host).Has(kSneaking) && !Party::Engine(guest).Has(kFighting); },
                "each game's cutscene reaches the other");

    WHEN("the host's cutscene ends first")
    {
        party.WorldScript(host, EnablePlayerControls());
        party.Until([&] { return Party::Engine(guest).Has(kFighting); }, "the guest's fighting comes back");

        THEN("movement stays taken on both: the guest's cutscene holds it")
        {
            CHECK(!Party::Engine(host).Has(kMovement));
            CHECK(!Party::Engine(guest).Has(kMovement));
            CHECK(Party::Engine(host).Has(kFighting));
        }
    }
}

SCENARIO("A guest joining mid-cutscene has its controls taken, and back when the cutscene ends", "[cutscene][join]")
{
    Party party(2, {}, false);
    party.Join(party.Guest(0));
    World& host = party.Host();
    FakeEngine& late = Party::Engine(party.Guest(1));

    party.WorldScript(host, DisablePlayerControls());
    party.Until([&] { return !Party::Engine(party.Guest(0)).Has(kMovement); }, "the first guest's movement is taken");

    party.Join(party.Guest(1));
    party.Until([&] { return !late.Has(kMovement); }, "the late guest's movement is taken");
    INFO("held by the host's cutscene, not its own"); CHECK(HoldsNothing(late.Holds, kThisGame));

    party.WorldScript(host, EnablePlayerControls());
    party.Until([&] { return late.Has(kMovement | kFighting); }, "the late guest's controls come back");
    CHECK(late.Holds.Held() == 0);
}

SCENARIO("A restriction stays with its game", "[cutscene]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();

    WHEN("a world script on the host takes fighting only")
    {
        party.WorldScript(host, DisablePlayerControls(false, true, false, false, false, false, false));
        CHECK(Party::Engine(host).Controls == 0xFFFFFFBF);
        // A marker after it: the guest has had every message the host sent before.
        party.WorldScript(host, DisablePlayerControls(true, false, false, false, false, false, false));
        party.Until([&] { return !Party::Engine(guest).Has(kMovement); }, "the marker reaches the guest");

        THEN("the guest can still fight")
        {
            CHECK(!Party::Engine(host).Has(kFighting));
            CHECK(Party::Engine(guest).Has(kFighting));
        }
    }
}

// Step 2 (cutscenes.md): what a story does to the player's body, each game does to its own player.
namespace
{
constexpr uint32_t kSinkhole = 0x0009C5E1; // another interior
constexpr uint32_t kMarker = 0x000A1B2C;   // an XMarker in the sinkhole (MQ206's Alias_TimeWound)
constexpr uint32_t kBack = 0x000A1B2D;     // one back in QASmoke (the vision over)
constexpr uint32_t kIdle = 0x0006A1F3;     // an idle (IdleForm)

void SceneWorld(FakeEngine& aEngine)
{
    PlayerCell(aEngine, kSmoke);
    aEngine.References[kMarker] = {.Cell = kSinkhole, .Position = {100.f, 200.f, 0.f}};
    aEngine.References[kBack] = {.Cell = kSmoke, .Position = {-50.f, 30.f, 0.f}};
}

LocalCall MoveTo(uint32_t aWho, uint32_t aMarker = kMarker)
{
    return {.Class = "ObjectReference", .Function = "MoveTo", .Self = LocalForm{aWho}, .Arguments = {LocalForm{aMarker}}};
}

bool At(const FakeEngine& acEngine, uint32_t aCell, float aX)
{
    const auto& cPlayer = acEngine.Actors.at(FakeEngine::kPlayer);
    return cPlayer.Cell == aCell && cPlayer.Position[0] == aX;
}

// The host's copy of the guest's character.
uint32_t GuestCharacter(const FakeEngine& acHost)
{
    for (const auto& [cId, cActor] : acHost.Actors)
        if (cActor.Copy && cActor.Player)
            return cId;
    return 0;
}
} // namespace

SCENARIO_METHOD(PartyOfTwo<SceneWorld>, "A story's MoveTo on the player moves each game's own player; the mirrored move leads no one", "[cutscene][body]")
{
    party.Until([&] { return GuestCharacter(host) != 0; }, "the host shows the guest's character");
    const size_t cHostTravels = host.Travels;

    // The vision and back: Game.GetPlayer().MoveTo(Alias_TimeWound), then MoveTo the way back, in one stage.
    party.WorldScript(party.Host(), MoveTo(FakeEngine::kPlayer));
    party.WorldScript(party.Host(), MoveTo(FakeEngine::kPlayer, kBack));
    party.Until([&] { return At(host, kSmoke, -50.f) && At(guest, kSmoke, -50.f); }, "both players are back");
    for (int i = 0; i < 60; ++i)
        party.Frame();

    THEN("the host travelled twice, its own moves: the guest's mirrored moves took no one along")
    {
        CHECK(host.Travels == cHostTravels + 2);
        CHECK(At(host, kSmoke, -50.f));
    }
    party.Agree("the games agree on the players back in QASmoke");
}

SCENARIO_METHOD(PartyOfTwo<SceneWorld>, "A story's idle on the player plays on each game's own player", "[cutscene][body]")
{
    party.WorldScript(party.Host(), {.Class = "Actor", .Function = "PlayIdle", .Self = LocalForm{FakeEngine::kPlayer},
                                     .Arguments = {LocalForm{kIdle}}});
    party.Until([&] { return !guest.Idles[FakeEngine::kPlayer].empty(); }, "the guest's player plays the idle");
    CHECK(host.Idles[FakeEngine::kPlayer] == std::vector<uint32_t>{kIdle});
    CHECK(guest.Idles[FakeEngine::kPlayer] == std::vector<uint32_t>{kIdle});
    THEN("no copy played it: each copy follows its owner")
    for (const auto& [cActor, cIdles] : host.Idles)
        CHECK(cActor == FakeEngine::kPlayer);
}

namespace
{
// Debug.SendAnimationEvent(akRef, asEventName): a global acting on its argument's graph (55380, 38048).
LocalCall SendAnimationEvent(uint32_t aWho, const char* acpEvent)
{
    return {.Class = "Debug", .Function = "SendAnimationEvent", .Arguments = {LocalForm{aWho}, std::string(acpEvent)}};
}
} // namespace

SCENARIO_METHOD(PartyOfTwo<SceneWorld>, "A story's Debug.SendAnimationEvent on a player plays on each game's own player", "[cutscene][body]")
{
    party.Until([&] { return GuestCharacter(host) != 0; }, "the host shows the guest's character");
    const std::vector<std::string> cEvent{"IdleForceDefaultState"};

    WHEN("on the host's player")
    {
        party.WorldScript(party.Host(), SendAnimationEvent(FakeEngine::kPlayer, "IdleForceDefaultState"));
        party.Until([&] { return !guest.GraphEvents[FakeEngine::kPlayer].empty(); }, "the guest's player gets the event");
        CHECK(host.GraphEvents[FakeEngine::kPlayer] == cEvent);
        CHECK(guest.GraphEvents[FakeEngine::kPlayer] == cEvent);
        THEN("no copy got it: each copy follows its owner")
        {
            CHECK(host.GraphEvents.size() == 1);
            CHECK(guest.GraphEvents.size() == 1);
        }
    }
    WHEN("on the guest's character, on the host")
    {
        const uint32_t cCharacter = GuestCharacter(host);
        party.WorldScript(party.Host(), SendAnimationEvent(cCharacter, "IdleForceDefaultState"));
        party.Until([&] { return !guest.GraphEvents[FakeEngine::kPlayer].empty(); }, "the guest's player gets the event");
        THEN("each game's own player, never the copy")
        {
            CHECK(host.GraphEvents[FakeEngine::kPlayer] == cEvent);
            CHECK(guest.GraphEvents[FakeEngine::kPlayer] == cEvent);
            CHECK(!host.GraphEvents.contains(cCharacter));
        }
    }
    // The duo's story-animation-event-reaches-guest: a queued call runs for the guest's character among its arguments.
    WHEN("on the guest's character, for that player")
    {
        const uint32_t cCharacter = GuestCharacter(host);
        for (const char* cpEvent : {"BleedOutStart", "BleedOutStop"})
            party.As(party.Host(), [&] { host.RunScript(SendAnimationEvent(cCharacter, cpEvent), cCharacter); });
        party.Until([&] { return guest.GraphEvents[FakeEngine::kPlayer].size() == 2; }, "the guest's player gets both events");
        THEN("the guest's own player alone, in order")
        {
            CHECK(guest.GraphEvents[FakeEngine::kPlayer] == std::vector<std::string>{"BleedOutStart", "BleedOutStop"});
            CHECK(host.GraphEvents.empty());
        }
    }
    WHEN("on a reference no player is")
    {
        party.WorldScript(party.Host(), SendAnimationEvent(kBack, "Open"));
        for (int i = 0; i < 30; ++i)
            party.Frame();
        THEN("the host's only: the world's reference is the host's")
        {
            CHECK(host.GraphEvents[kBack] == std::vector<std::string>{"Open"});
            CHECK(guest.GraphEvents.empty());
        }
    }
}

namespace
{
constexpr uint32_t kFadeToBlack = 0x000F756D; // FadeToBlackImod
LocalCall Imod(const char* acpFunction)
{
    return {.Class = "ImageSpaceModifier", .Function = acpFunction, .Self = LocalForm{kFadeToBlack},
            .Arguments = std::string_view(acpFunction) == "Apply" ? std::vector<LocalValue>{1.f} : std::vector<LocalValue>{}};
}
LocalCall Shake()
{
    return {.Class = "Game", .Function = "ShakeCamera", .Arguments = {std::monostate{}, 0.5f, 2.0f}};
}
} // namespace

// cutscene-fade-reaches-party, guest-cutscene-reaches-host: in a cutscene a world script's fade (and shake) reaches the
// other game, clears with its Remove, and the controls come back with the cutscene's game.
SCENARIO("A cutscene's fade and shake reach the other game and clear with it", "[cutscene][screen]")
{
    const bool cOnHost = GENERATE(true, false);
    INFO((cOnHost ? "the host's cutscene" : "the guest's cutscene"));
    Party party;
    World& scripted = cOnHost ? party.Host() : party.Guest();
    World& other = cOnHost ? party.Guest() : party.Host();
    auto& here = Party::Engine(scripted);
    auto& there = Party::Engine(other);

    party.WorldScript(scripted, DisablePlayerControls());
    party.Until([&] { return !there.Has(kMovement); }, "the cutscene takes the other game's controls");
    party.WorldScript(scripted, Imod("Apply"));
    party.WorldScript(scripted, Shake());
    party.Until([&] { return there.Imods.contains(kFadeToBlack) && there.ShakeSeconds > 0; }, "the other game fades to black and shakes");
    CHECK(here.Imods.contains(kFadeToBlack));

    party.WorldScript(scripted, Imod("Remove"));
    party.Until([&] { return !there.Imods.contains(kFadeToBlack); }, "the other game's fade clears with it");
    CHECK(here.Imods.empty());
    party.WorldScript(scripted, EnablePlayerControls());
    party.Until([&] { return there.Has(kMovement | kFighting) && here.Has(kMovement | kFighting); }, "the controls come back with it");
}

// screen-reaches-party: outside a cutscene too, the host's script's shake and fade are the party's; no controls taken.
SCENARIO("The host's script's shake and fade outside a cutscene reach the guest", "[cutscene][screen]")
{
    Party party;
    auto const& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.WorldScript(party.Host(), Shake());
    party.WorldScript(party.Host(), Imod("Apply"));
    party.Until([&] { return guest.ShakeSeconds > 0 && guest.Imods.contains(kFadeToBlack); }, "the guest's screen shakes and fades");
    CHECK(host.Imods.contains(kFadeToBlack));
    party.WorldScript(party.Host(), Imod("Remove"));
    party.Until([&] { return guest.Imods.empty(); }, "the guest's fade clears with the host's");
    CHECK(guest.Has(kMovement | kFighting | kMainFour));
}

// A shared cutscene and the guest player's own moment overlap on the guest (PartyNatives' holds).
SCENARIO("The host's cutscene and the guest player's own moment: the first to end gives back only what the other holds not",
         "[cutscene]")
{
    constexpr uint32_t cTaken = 0xFFFFFABE; // movement and jumping, fighting, menus: as Skyrim takes them
    Party party;
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    const auto cOwn = [&](const LocalCall& acCall) {
        party.As(party.Guest(), [&] { guest.RunScript(acCall, GuestScripts::kThisPlayer); });
    };
    const auto cBothBack = [&] { return host.Controls == FakeEngine::kAllControls && guest.Controls == FakeEngine::kAllControls; };

    WHEN("the guest's own moment ends first")
    {
        party.WorldScript(party.Host(), DisablePlayerControls());
        party.Until([&] { return host.Controls == cTaken && guest.Controls == cTaken; }, "the host's cutscene takes both games' controls");
        cOwn(DisablePlayerControls());
        cOwn(EnablePlayerControls());
        cOwn(Shake());
        party.Until([&] { return guest.ShakeSeconds > 0; }, "the guest's own shake");
        THEN("the host's cutscene still holds the guest's") CHECK(guest.Controls == cTaken);
        party.WorldScript(party.Host(), EnablePlayerControls());
        party.Until(cBothBack, "both games' controls come back with the host's cutscene");
    }
    WHEN("the host's cutscene ends first")
    {
        cOwn(DisablePlayerControls());
        party.Until([&] { return guest.Controls == cTaken; }, "the guest's own moment takes its controls");
        party.WorldScript(party.Host(), DisablePlayerControls());
        party.WorldScript(party.Host(), EnablePlayerControls());
        party.WorldScript(party.Host(), Shake()); // a marker: the guest has had the host's calls before it
        party.Until([&] { return guest.ShakeSeconds > 0; }, "the marker reaches the guest");
        THEN("the guest's own moment still holds its controls") CHECK(guest.Controls == cTaken);
        cOwn(EnablePlayerControls());
        party.Until(cBothBack, "both games' controls come back with the guest's moment");
    }
}
