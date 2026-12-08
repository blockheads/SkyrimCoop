#pragma once

// Tier 2 (docs/design/testing.md): whole games in this process, each a World with its real services on a fake engine,
// the host's rules (HostAuthority) on the host's network. The host's game joins in-process as in Skyrim; guests join
// through the network as from another machine: MemoryLine's in test time, or enet on loopback under COOP_NET.
#include <catch2/catch.hpp>

#include "FakeEngine.h"
#include "FakeSteam.h"
#include "MemoryLine.h"
#include "UdpRelay.h"

#include <characters/HeldCopyComponent.h>
#include <core/RunningGame.h>
#include <core/HostNetwork.h>
#include <game/HostService.h>
#include <core/TransportService.h>
#include <core/World.h>

#include <NoCopyMove.h>

#include <chrono>
#include <cstdlib>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace GameTest
{
// The plugins' world, the same in every game: what each game's engine holds before anyone joins.
using WorldPlugins = std::function<void(FakeEngine&)>;

struct Party
{
    // The host's game ("Dovahkiin") hosting (HostService) and aGuests guests ("Lydia", "Aela", "Serana"), joined
    // unless aJoin is false; each game loaded acPlugins first. With acNet: the guests' line, else COOP_NET's.
    explicit Party(size_t aGuests = 1, const WorldPlugins& acPlugins = {}, bool aJoin = true,
                   const std::optional<NetConditions>& acNet = {});

    // aGuest joins (again): on a line with the party's conditions, or under COOP_NET through its relay.
    void Join(World& aGuest);

    // The checksum: each reference in a cell the host and a guest both have loaded, where the two differ.
    std::vector<std::string> Differences();

    // The actor checksum: each actor a game owns in the session has one copy on every other game, matching it; a copy
    // a guest holds for a host NPC that went (HeldCopyComponent) is as the host's or hidden; no other actor is a copy.
    std::vector<std::string> ActorDifferences();

    // Frames until the games agree on every actor (ActorDifferences), failing with the differences left.
    void Agree(const std::string& acStep);

    ~Party();
    NO_COPY_MOVE(Party);

    [[nodiscard]] size_t GameCount() const
    {
        return m_games.size();
    }
    World& Host()
    {
        return *m_games[0];
    }
    World& Guest(size_t aIndex = 0)
    {
        return *m_games[1 + aIndex];
    }
    static FakeEngine& Engine(World& aGame)
    {
        return aGame.ctx().at<FakeEngine&>();
    }

    static FakeSteam& Steam(World& aGame)
    {
        return aGame.ctx().at<FakeSteam&>();
    }

    // aAction on aGame: World::Get() is that game while it runs.
    void As(World& aGame, const std::function<void()>& aAction);

    static constexpr double kFrameMs = 1000.0 / 60.0;

    // aMs of time (a 60 fps frame by default; under COOP_NET waited on the wall clock), then one frame of every game
    // (the host's runs its network and rules, HostService::OnUpdate).
    void Frame(std::optional<double> aMs = {});

    // aMs of time, then one frame of aGame alone, the others standing still (to order what each game does).
    void Step(World& aGame, std::optional<double> aMs = {});

    // The games' time to aWhen, no frame run (the engine's part of a frame before our update; a game's own moment).
    template <class Duration> void TimeTo(std::chrono::time_point<std::chrono::steady_clock, Duration> aWhen)
    {
        TimeToPoint(std::chrono::time_point_cast<GameClock::Point::duration>(aWhen));
    }

    // One frame of every game (or of apOnly) at aMs after aStart of the games' time: uneven frames, a stall.
    void FrameAt(GameClock::Point aStart, double aMs, World* apOnly = nullptr);

    // Frames for aMs of time.
    void Run(double aMs);

    // Frames until aDone; fails naming acStep if it is not done within 30 s of the games' time (60 s on a
    // conditioned line), or aTimeout if longer, with acWhy read then. With apOnly, only that game's frames.
    void Until(const std::function<bool()>& aDone, const std::string& acStep,
               const std::function<std::string()>& acWhy = {}, World* apOnly = nullptr,
               std::chrono::seconds aTimeout = std::chrono::seconds{0});

    // The guests' line has a delay, jitter or loss (MemoryLine's, or under COOP_NET UdpRelay's).
    [[nodiscard]] bool Conditioned() const noexcept
    {
        return m_net.Any();
    }

    // A script on aGame, no player's action behind it (a quest's stage fragment).
    void WorldScript(World& aGame, const LocalCall& acCall);

    // aGuest leaves the session.
    void Leave(World& aGuest);

  private:
    void PumpRelays();
    void Advance(std::optional<double> aMs);
    void TimeToPoint(GameClock::Point aWhen);

    // The host's first port; scripts/check.sh gives each shard its own (GAMETESTS_PORT).
    static uint16_t Port();
    NetConditions m_net = NetConditions::FromEnvironment();
    std::map<World*, std::unique_ptr<UdpRelay>> m_relays;
    std::chrono::steady_clock::time_point m_lastFrame = std::chrono::steady_clock::now(); // under COOP_NET
    std::unique_ptr<World> NewGame(const char* acpName, const WorldPlugins& acPlugins);

    std::vector<std::unique_ptr<World>> m_games;
};
} // namespace GameTest

using namespace GameTest;
