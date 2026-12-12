#pragma once
#include <core/Versions.h>
#include <deque>
#include <fake/FakePlayback.h>
#include <fake/FakeSave.h>
#include <fake/Party.h>
#include <game/NetworkGame.h>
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
    uint64_t account;
    NetworkGame net;

    TransportPlayer(const std::map<uint16_t, uint64_t>& aAccounts, uint64_t aAccount, LocalInstall aInstall)
        : account(aAccount), net({items, &copies, &playback, &playback, &files}, std::move(aInstall),
                                 [&aAccounts](uint16_t aPort) -> uint64_t {
                                     const auto it = aAccounts.find(aPort);
                                     return it == aAccounts.end() ? 0 : it->second;
                                 })
    {
        files.result = LoadResult::Pending;
    }

    [[nodiscard]] Character Current() const
    {
        Character record{CharacterId{account + 100}, first, items.bag, StoryId{77}, 0, true, account};
        auto& sheet = record.sheet.emplace();
        sheet.name = copies.player ? copies.player->looks.name : std::to_string(account);
        sheet.base = "player base";
        sheet.level = 12;
        for (uint8_t id = 6; id <= 23; ++id)
            sheet.values[id] = 50;
        sheet.permanent = {{24, 100}, {25, 110}, {26, 120}, {32, 300}};
        sheet.values.insert(sheet.permanent.begin(), sheet.permanent.end());
        sheet.values[133] = 2;
        return record;
    }

    void BetweenFrames()
    {
        net.BetweenFrames();
        if (!net.Playing() || net.Playing()->Loading() != LoadResult::Pending)
            return;
        REQUIRE(files.loads == 1);
        net.Callbacks()->replaced = true;
        files.FinishLoad();
        const auto proof = FakeSave::NativeLoad("SkyrimCoop123", "SkyrimCoop123.ess");
        net.Playing()->Loaded({files.key, CheckTransfer(proof, true, false)});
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
        for (auto& player : players)
            player.BetweenFrames();
        ++now;
        for (auto& player : players)
            player.net.Update(now + (&player == &local ? 0 : guestOffset));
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
        local.files.onSave = [this] { host.Playing()->Files({local.files.key, local.files.saved}); };
        port = host.Host(aWorld, local.Current());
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
    }

    void Choose(TransportPlayer& aPlayer)
    {
        Until([&] { return aPlayer.net.Offer().has_value(); });
        const auto& offer = *aPlayer.net.Offer();
        REQUIRE(offer.records.empty());
        const auto current = aPlayer.Current();
        const auto rows = Choices(offer, {}, &current, nullptr);
        REQUIRE(rows.size() == 1);
        const auto selection = Pick(rows.front(), offer, {}, &current, nullptr);
        REQUIRE(selection);
        REQUIRE(aPlayer.net.Choose(*selection));
    }

    void Connect()
    {
        const auto carried = there.bag;
        Host();
        Dial(visitor);
        Choose(visitor);
        Until([&] { return guest.InParty(); });
        REQUIRE(guest.Playing());
        REQUIRE(guest.Playing()->World() == world);
        REQUIRE(host.Playing()->HostItems()->JoinOrder().size() == 2);
        REQUIRE(visitor.files.loads == 1);
        REQUIRE(visitor.files.inherited == here.bag);
        REQUIRE(there.bag == carried);
        // Ready also brings the host's initial counts. Apply those before the next native edit.
        Step();
        const auto view = guest.Playing()->Items().Status();
        for (const auto& [item, count] : carried)
        {
            REQUIRE(view->CountStack(item) == count);
            REQUIRE(host.Playing()->HostItems()->CountStack(view->player, item) == count);
        }
    }
};
} // namespace Coop::Tests
