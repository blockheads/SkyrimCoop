#pragma once
#include <core/Versions.h>
#include <deque>
#include <fake/FakePlay.h>
#include <fake/FakePlayback.h>
#include <fake/FakeQuests.h>
#include <fake/FakeSave.h>
#include <fake/FakeScenes.h>
#include <fake/Party.h>
#include <game/NetworkGame.h>
#include <game/PlaySession.h>
#include <join/rules/Picker.h>
#include <map>
#include <string>
#include <utility>

namespace Coop::Tests
{
// The sockets supply the source ports. Only ports opened for these players have an account.
struct TransportPlayer
{
    FakeInventory items;
    FakeCopies copies;
    FakePlayback playback{copies};
    FakeSave files{items, copies};
    FakeQuests journal;
    FakeScenes screen;
    uint64_t account;
    NetworkGame net;
    FakePlay native{files, account};
    PlaySession play{net, native};

    TransportPlayer(const std::map<uint16_t, uint64_t>& aAccounts, uint64_t aAccount, LocalInstall aInstall)
        : account(aAccount),
          net({.inventory = items, .copies = &copies, .movement = &playback, .animation = &playback,
               .saves = &files, .quests = &journal, .scenes = &screen},
              std::move(aInstall), aAccount, [&aAccounts](uint16_t aPort) -> uint64_t {
                  const auto it = aAccounts.find(aPort);
                  return it == aAccounts.end() ? 0 : it->second;
              })
    {
    }

    void Frame(uint64_t aNow, bool aCreating = false)
    {
        native.frame.now = aNow;
        play.BetweenFrames(aCreating);
        copies.Render();
    }
};

struct TransportGames
{
    std::map<uint16_t, uint64_t> accounts;
    std::deque<TransportPlayer> players;
    LocalInstall install{"same", {Versions::Pack(1, 7, 104), Versions::Pack(2, 3, 1)}, {{{"Skyrim.esm", 0, false}}}};

    TransportPlayer& Add(LocalInstall aInstall)
    {
        return players.emplace_back(accounts, 76561198000000011ULL + players.size(), std::move(aInstall));
    }

    TransportPlayer& local = Add(install);
    TransportPlayer& visitor = Add(install);
    NetworkGame& host = local.net;
    NetworkGame& guest = visitor.net;
    FakeInventory& here = local.items;
    FakeInventory& there = visitor.items;
    uint16_t port{};
    uint64_t now{1000};
    uint64_t guestOffset{};

    void Step()
    {
        ++now;
        for (auto& player : players)
            player.Frame(now + (&player == &local ? 0 : guestOffset));
    }

    void Until(auto aDone)
    {
        for (int frame = 0; frame < 1000 && !aDone(); ++frame)
            Step();
        CAPTURE(now, host.Problem(), guest.Problem());
        REQUIRE(aDone());
    }

    void Host(WorldId aWorld = world)
    {
        local.native.nextWorld = aWorld;
        port = local.play.Host(local.account);
        REQUIRE(port);
        accounts.clear();
        accounts.emplace(port, local.account);
    }

    void Dial(TransportPlayer& aPlayer)
    {
        const auto source = aPlayer.net.OpenGuest();
        REQUIRE(source);
        REQUIRE(accounts.emplace(source, aPlayer.account).second);
        REQUIRE(aPlayer.net.Connect(port));
        aPlayer.play.Joining(aPlayer.account);
    }

    void Choose(TransportPlayer& aPlayer)
    {
        Until([&] { return aPlayer.net.Offer().has_value(); });
        const auto& offer = *aPlayer.net.Offer();
        REQUIRE(offer.records.empty());
        const auto current = aPlayer.native.Current();
        const auto rows = Choices(offer, {}, &current, nullptr);
        REQUIRE(rows.size() == 1);
        const auto selection = Pick(rows.front(), offer, {}, &current, nullptr);
        REQUIRE(selection);
        REQUIRE(aPlayer.net.Choose(*selection));
        aPlayer.play.Selected();
    }

    void Connect()
    {
        const auto carried = there.ReadStacks({});
        REQUIRE(carried);
        Host();
        Dial(visitor);
        Choose(visitor);
        Until([&] { return guest.InParty(); });
        REQUIRE(guest.Playing());
        REQUIRE(guest.Playing()->World() == world);
        REQUIRE(host.Playing()->HostItems()->JoinOrder().size() == 2);
        REQUIRE(visitor.files.loads == 1);
        REQUIRE(visitor.files.inherited == here.bag);
        // An adjustment leaves a zero in the fake's write log. Skyrim reports only extant stacks.
        REQUIRE(there.ReadStacks({}) == carried);
        // Ready also brings the host's initial counts. Apply those before the next native edit.
        Step();
        const auto view = guest.Playing()->Items().Status();
        for (const auto& [item, count] : *carried)
        {
            REQUIRE(view->CountStack(item) == count);
            REQUIRE(host.Playing()->HostItems()->CountStack(view->player, item) == count);
        }
    }
};
} // namespace Coop::Tests
