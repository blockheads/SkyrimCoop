#pragma once
#include <fake/FakeFollowers.h>
#include <fake/FakeHolders.h>
#include <fake/FakeSave.h>
#include <fake/FixtureGame.h>
#include <fake/PlaybackGames.h>

namespace Coop::Tests
{
constexpr ItemId keepsake{555}, boots{777}, token{333};
constexpr CharacterId hostId{801}, guestId{802};
constexpr WorldId rewindWorld{240}, nextWorld{241};

struct SaveFeatures
{
    const CellPort* cells{};
    TimePort* time{};
    DialoguePort* dialogue{};
    WorldPort* objects{};
    CrimePort* crime{};
    QuestPort* quests{};
    MapPort* maps{};
    ScenePort* scenes{};
};

struct SaveGames
{
    FakeInventory homeBag, awayBag;
    FakeHolders homeHolders{homeBag}, awayHolders{awayBag};
    FakeCopies homeActors, awayActors;
    FakePlayback home{homeActors}, away{awayActors};
    FakeFollowers followers;
    FakeSave writer{homeBag, homeActors}, reader{awayBag, awayActors};
    // A guest may lose its local copy between advertising it and being told to load.
    std::shared_ptr<SaveLibrary> held{std::make_shared<SaveLibrary>()};
    FixtureGame host;
    Game guest;
    Character brought{guestId, second, {{StackKey{boots}, 2}, {goldStack, 41}}, StoryId{77}, 999};
    uint64_t now{1200};
    explicit SaveGames(SaveFeatures aHome = {}, SaveFeatures aAway = {})
        : host{world,
               ana,
               ana,
               first,
               {.inventory = homeBag,
                .copies = &homeActors,
                .cells = aHome.cells,
                .movement = &home,
                .animation = &home,
                .saves = &writer,
                .holders = &homeHolders,
                .time = aHome.time,
                .dialogue = aHome.dialogue,
                .objects = aHome.objects,
                .crime = aHome.crime,
                .followers = &followers,
                .quests = aHome.quests,
                .maps = aHome.maps,
                .scenes = aHome.scenes}},
          guest{world,
                ben,
                ana,
                second,
                {.inventory = awayBag,
                 .copies = &awayActors,
                 .cells = aAway.cells,
                 .movement = &away,
                 .animation = &away,
                 .saves = &reader,
                 .holders = &awayHolders,
                 .time = aAway.time,
                 .dialogue = aAway.dialogue,
                 .objects = aAway.objects,
                 .crime = aAway.crime,
                 .quests = aAway.quests,
                 .maps = aAway.maps,
                 .scenes = aAway.scenes,
                 .library = held}}
    {
        writer.playerPlace = &home.player;
        reader.playerPlace = &away.player;
        writer.OpenHost(host, hostId, {{StackKey{keepsake}, 8}, {goldStack, 12}});
        host.HostItems()->Place({cup, plainMug, true});
        homeBag.objects[cup] = true;
        homeBag.stacks[cup] = {plainMug, 1};
        home.local[guard.actor] = source;
        Frame(4);
    }
    void Resume(WorldId aNext, const NativeSave& aFiles)
    {
        writer.Resume(host, aNext, aFiles);
        writer.ObservePlaced(host, cup);
        home.local[guard.actor].world = aNext;
    }
    void Deliver()
    {
        for (auto& packet : host.Outgoing())
            guest.Bind(ana).Receive(std::move(packet.bytes));
        guest.UpdateAt(now);
    }
    void Frame(int aCount = 1)
    {
        for (int i = 0; i < aCount; ++i)
        {
            for (auto& packet : guest.Outgoing())
                host.Bind(ben).Receive(std::move(packet.bytes));
            host.UpdateAt(now);
            Deliver();
            host.BetweenFrames();
            guest.BetweenFrames();
            homeActors.Render();
            awayActors.Render();
            ++now;
        }
    }
    void PickUp()
    {
        REQUIRE(guest.Entry().phase == EntryPhase::Waiting);
        REQUIRE(writer.key == guest.Entry().key);
        REQUIRE_FALSE(writer.saved.game.empty());
        host.Files({writer.key, writer.saved});
    }
    NativeSave SaveNow()
    {
        const auto before = writer.saves;
        std::optional<WorldSave> point;
        int remaining = 5;
        while (!point && remaining > 0)
        {
            Frame();
            point = host.SavePoint();
            --remaining;
        }
        REQUIRE(writer.Write(point));
        Frame(remaining + 1);
        REQUIRE(writer.saves == before + 1);
        return writer.saved;
    }
    void Arrive()
    {
        REQUIRE(host.Enter(ben, brought));
        Frame(4);
        PickUp();
        Frame(18);
        REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    }
};
} // namespace Coop::Tests
