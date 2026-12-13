#pragma once
#include <fake/FakeKillMoves.h>
#include <fake/FakeMounts.h>
#include <fake/FakePlay.h>
#include <fake/PlaybackGames.h>
#include <game/PlaySession.h>

namespace Coop::Tests
{
// Exercise the published native callbacks while PlaySession pauses the host before a revert.
struct LoadingHost
{
    FakeInventory items;
    FakeCopies actors;
    FakePlayback playback{actors};
    FakeSave files{items, actors};
    FakeMounts mounts{playback};
    FakeKillMoves pairs{playback.positions};
    FakePlay native{files, 101};
    NetworkGame net{{.inventory = items, .copies = &actors, .movement = &playback, .animation = &playback,
                     .saves = &files, .mounts = &mounts, .kills = &pairs},
                    {}, native.account, {}};
    PlaySession session{net, native};
    ActorLife player;
    uint64_t now{1200};

    LoadingHost()
    {
        REQUIRE(session.Host(native.account));
        Frame();
        player = net.Playing()->Actors().Status()->local;
        Register(player, 20);
        Register(guard, 301);
        Frame(6);
        REQUIRE(native.input);
        REQUIRE(native.input->CanAct());
    }
    void Register(ActorLife aBody, uint32_t aForm)
    {
        const ActorKey key{world, aBody, aForm, 2, 3, 4};
        playback.local[aBody.actor] = key;
        playback.positions[aBody.actor] = {hall, 65};
        pairs.actors[aBody.actor] = {.key = key, .hasClip = true, .player = aBody == player};
        pairs.eligibility[aBody.actor] = {key, aBody == player, false, false, true, false};
        net.Playing()->Actors().Report(Dressed(aBody));
    }
    void Frame(int aCount = 1)
    {
        for (int i = 0; i < aCount; ++i)
        {
            native.frame.now = now;
            session.BetweenFrames(false);
            actors.Render();
            now += 33;
        }
    }
    void Pending()
    {
        native.frame.ordinary = LoadResult::Pending;
        native.frame.changingWorld = true;
        Frame(2);
        REQUIRE_FALSE(net.Held());
        REQUIRE_FALSE(native.input->CanAct());
    }
    void Refuse()
    {
        native.frame.ordinary = LoadResult::Refused;
        native.frame.changingWorld = false;
        Frame(2);
        REQUIRE(native.input->CanAct());
    }
};
} // namespace Coop::Tests
