#pragma once
#include <algorithm>
#include <cmath>
#include <deque>
#include <core/Lookup.h>
#include <fake/FakeSave.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <fake/PlaybackGames.h>
#include <physics/BodyPort.h>
#include <physics/rules/Playback.h>
#include <utility>

namespace Coop::Tests
{
constexpr BodyId bucket{SubjectId{0x1263}}, saucer{SubjectId{0x1264}}, fallen{guard.actor, guard.life};

// One solver step at this angular velocity (radians a second, world space).
inline BodyRotation Turned(const BodyRotation& q, const BodyVector& aSpeed, float aSeconds)
{
    const float rate = std::hypot(aSpeed.x, aSpeed.y, aSpeed.z), half = rate * aSeconds / 2;
    if (rate == 0)
        return q;
    const float s = std::sin(half) / rate, w = std::cos(half);
    const BodyVector v{aSpeed.x * s, aSpeed.y * s, aSpeed.z * s};
    return {w * q.x + v.x * q.w + v.y * q.z - v.z * q.y, w * q.y + v.y * q.w + v.z * q.x - v.x * q.z,
            w * q.z + v.z * q.w + v.x * q.y - v.y * q.x, w * q.w - v.x * q.x - v.y * q.y - v.z * q.z};
}

struct FakeBodies final : BodyPort
{
    BodyScene scene;
    // Graph events and physics presentation see the same native actor knock state.
    std::map<SubjectId, uint8_t>* knock{};
    // With these, a dead actor's ragdoll starts by itself, ragdollDelay body frames after its death.
    const std::map<SubjectId, NativeActor>* dying{};
    int ragdollDelay{};
    std::map<BodyId, int> dyingFrames;
    // The furthest a body was drawn off its bone. A written position reaches the skeleton a frame later, a body the
    // solver moved reaches it at once (three traces of ragdoll-lies-as-host).
    float stray{};
    std::map<SubjectId, uint32_t> exteriors;
    // Outdoors in this worldspace: a lying actor's reference follows its first body, and its cell changes in the same
    // frame (ragdoll-lies-as-host-hillside, 2026-12-20).
    uint32_t outdoors{};
    void FollowCell(BodyRead& aRead) const
    {
        auto& root = aRead.sample.root;
        if (!outdoors || aRead.sample.id.life == LifeId{})
            return;
        if (!aRead.sample.parts.empty())
            root.x = aRead.sample.parts.front().position.x;
        root.cell = GeneratedCell(outdoors, static_cast<int32_t>(std::floor(root.x / 4096.f)), 0);
    }
    [[nodiscard]] uint32_t Exterior(SubjectId aCell) const override
    {
        const auto it = exteriors.find(aCell);
        return it == exteriors.end() ? 0 : it->second;
    }
    std::vector<BodyCommand> writes;
    std::map<BodyId, BodyGroup> groups;
    std::map<BodyId, int> reads;
    std::map<SubjectId, BodySetting> applied;
    std::set<BodyId> unloaded, keyframed;
    std::map<BodyId, RigidPose> nodes;
    // A jointed group (a container's ragdoll): awake after a place or steer step, its joints hold the last part this
    // far (radians) off the written pose. Skyrim's held 0.4 to 0.9 degrees, and steering never removed it.
    std::map<BodyId, float> jointSettle;
    // One Havok island: a place of one member wakes the others. mateDrifts wakes (negative: every one) step the island
    // before it sleeps again, and leave a woken jointed mate's last part mateSettle radians off, asleep.
    std::map<BodyId, int> islands;
    int mateDrifts{};
    float mateSettle{0.04f};
    // A contact holds one loose body this far (radians) off a pose it was placed or steered to while awake (MQ206's
    // bloody skull: 1 degree, and steering never removed it).
    std::map<BodyId, float> contactTurn;
    // One island of clutter (the Bannered Mare's tables): a member steered this frame keeps every member awake; with
    // none steered the island sleeps, except a body placed this frame (its collide step).
    std::map<BodyId, int> piles;
    // Bodies touching on this game (drop_on_bottles 20261220-230407): a place wakes the bodies it touches. A place
    // made while a touching body is awake off a placed pose (steered, moving, held or pushed) overlaps it: in the steps
    // after, the solver pushes the placed body shove units up, driftStep a step, refusing its sleep until it stops
    // (4 units in 0.5 s under sleep writes, then asleep where it was pushed). A touching body placed and not moved
    // since does not overlap.
    std::map<BodyId, std::set<BodyId>> touching;
    float shove{}, driftStep{1};
    std::map<BodyId, float> drifting;
    std::set<BodyId> onPlace;
    // Pushed with no write of ours (warehouse_traps_hurt_both: a played rock or a capsule shoves a rock settled long
    // before): Havok deactivates it once the push ends, where it lies.
    std::set<BodyId> selfSleep;
    // A body lying on another (pile_carry_release 20261221-001421: wheel 1 on wheel 0). Awake with no write in a step
    // and both played (BodyGroups::Decide passes them), it falls at gravity units/s² through the one below.
    std::map<BodyId, BodyId> restsOn;
    float gravity{};
    float seconds{0.033f};
    bool followNode{true};
    bool neighborMoving{};
    // Non-synced bodies sharing a Havok island with a resting body (drop_on_bottles 20261221-072551: a copy's
    // kCharacter=7 rigid body, 62447). Checked by StillToSleep on Sleep/PlaceAsleep, as DeactivateIsland does.
    struct IslandNeighbor
    {
        uint8_t motion{3};
        float speed{};
        float turn{};
    };
    std::map<BodyId, std::vector<IslandNeighbor>> islandNeighbors;
    // A rest Havok caught mid-rock (072551 bottle 4): left awake, gravity rolls it rollStep a frame toward its valley x
    // and Havok sleeps it once there.
    std::map<BodyId, float> rollValley;
    float rollStep{0.4f};
    bool blocked{};
    bool graphPaused{};
    // Skyrim's knock update (39896) runs on the animation workers, up to this often between two body frames. The first
    // ends the lead-in. The next raises a lying actor nobody holds: a ragdoll just gone limp counts as still (37689).
    struct Limp
    {
        int updates{};
        bool event{};
        std::optional<Fall> fall;
    };
    int knockUpdates{};
    std::map<BodyId, Limp> limp;
    int selfRaised{};
    void KnockHere(BodyId aId) // An explosion in this game alone.
    {
        Add(aId, At(aId).sample.root.x, BodyPhase::Down);
        limp[aId] = {};
    }
    int releases{};
    int clears{};
    // A script's SetMotionType: keyframed, and dynamic again.
    void Keyframe(BodyId aId)
    {
        keyframed.insert(aId);
        scene.settings.push_back({{aId.subject, 4, false}, At(aId).model});
    }
    void Free(BodyId aId, uint32_t aMotion)
    {
        keyframed.erase(aId);
        scene.settings.push_back({{aId.subject, aMotion, true}, At(aId).model});
    }
    BodyRead& Add(BodyId aId, float aX = 0, BodyPhase aPhase = BodyPhase::Loose)
    {
        auto& read = scene.reads[aId];
        read = {{{aId.subject, aId.life}, {}, 0, aPhase, {hall, aX}}, 1};
        if (aPhase != BodyPhase::Standing)
            read.sample.parts = {{{aX, 0, 0}}};
        else
            read.model = 2; // Standing identifies the node, lying identifies the first bone.
        if (aPhase == BodyPhase::Down || aPhase == BodyPhase::Dead)
        {
            read.sample.root.lying = true;
            read.sample.parts.push_back({{aX, 0, 10}});
        }
        FollowCell(read);
        return read;
    }
    BodyRead& At(BodyId aId = bucket)
    {
        return scene.reads.at(aId);
    }
    void Move(BodyId aId, float aX)
    {
        auto& seen = At(aId);
        seen.changed = seen.awake = true;
        onPlace.erase(aId);
        seen.sample.root.x = aX;
        for (auto& part : seen.sample.parts)
            part.position.x = aX;
        FollowCell(seen);
    }
    [[nodiscard]] std::optional<BodyRead> Inspect(SubjectId aObject) const override
    {
        const BodyId id{aObject};
        if (!unloaded.contains(id) && !keyframed.contains(id) && scene.reads.contains(id))
            return scene.reads.at(id);
        return {};
    }
    BodyScene Read(const CopyView&, std::span<const ActorSource>, std::span<const BodyId> aWatch,
                   std::span<const BodyId> aSleeping) override
    {
        BodyScene result;
        if (blocked)
            return result;
        result.observed = true;
        result.settings.swap(scene.settings);
        for (auto& [id, read] : scene.reads)
        {
            if (const auto* actor = dying ? Find(*dying, id.subject) : nullptr;
                actor && actor->state.dead && read.sample.phase != BodyPhase::Dead && dyingFrames[id]++ >= ragdollDelay)
                Add(id, read.sample.root.x, BodyPhase::Dead).awake = true;
            if (knock && id.life != LifeId{} && read.sample.phase != BodyPhase::Dead)
            {
                const auto state = (*knock)[id.subject];
                if (state == 2 && read.sample.phase == BodyPhase::Standing)
                {
                    Add(id, read.sample.root.x, BodyPhase::Down);
                    if (knockUpdates)
                        limp[id] = {.event = true};
                }
                if (state == 5)
                    read.sample.phase = BodyPhase::Rising;
            }
            if (id.life != LifeId{} && read.held)
                result.grabbedActor = id;
            // Skyrim (19826): a body moving itself has its reference follow its node, which marks the reference moved.
            if (read.changed && read.awake && !read.placed && read.sample.phase == BodyPhase::Loose && followNode)
                read.placed = read.followed = true;
            const bool asleep = read.sample.phase == BodyPhase::Dead && !read.held && !read.awake &&
                                std::ranges::binary_search(aSleeping, id);
            if (!asleep && !unloaded.contains(id) && !keyframed.contains(id) &&
                (id.life != LifeId{} || read.touched || read.changed || read.held ||
                 std::ranges::find(aWatch, id) != aWatch.end()))
            {
                ++reads[id];
                result.reads.emplace(id, read);
            }
            read.touched = read.changed = read.placed = read.followed = false;
            read.followApart = 0;
            read.axis = {};
        }
        return result;
    }
    uint64_t knockClock{};
    void UpdateKnocks(std::span<const BodyCommand> aCommands)
    {
        knockClock += 33; // One frame of BodyGames.
        for (auto& [id, body] : limp)
        {
            auto& phase = At(id).sample.phase;
            const auto command = std::ranges::find(aCommands, id, &BodyCommand::id);
            const uint8_t state = phase == BodyPhase::Down ? 1 : phase == BodyPhase::Rising ? 5 : 0;
            body.fall = FollowFall(body.fall, {true, phase == BodyPhase::Dead, state, !unloaded.contains(id),
                                               command == aCommands.end() ? KnockStep::None : command->knock,
                                               std::exchange(body.event, false), knockClock});
            body.updates += knockUpdates;
            if (body.updates < 2 || body.fall || phase != BodyPhase::Down)
                continue;
            phase = BodyPhase::Rising;
            ++selfRaised;
            if (knock)
                (*knock)[id.subject] = 5;
        }
        std::erase_if(limp, [&](const auto& aRow) { return At(aRow.first).sample.phase != BodyPhase::Down; });
    }
    void Present(std::span<const BodyCommand> aCommands) override
    {
        groups.clear();
        std::set<int> steered;
        std::set<BodyId> placed, placedNow;
        for (const auto& command : aCommands)
            if (command.write == BodyWrite::Place || command.write == BodyWrite::PlaceAsleep)
                placedNow.insert(command.id);
        for (auto it = drifting.begin(); it != drifting.end();)
        {
            auto& read = At(it->first);
            const float step = std::min(driftStep, it->second);
            auto& part = read.sample.parts.front();
            part.position.z += step;
            read.sample.root.z += step;
            read.awake = true;
            it->second -= step;
            // Pushed: moving at the push's speed, still once it ends.
            part.linear.z = it->second > 0 ? step / seconds : 0;
            onPlace.erase(it->first);
            if (it->second <= 0 && selfSleep.contains(it->first))
                read.awake = false;
            it = it->second > 0 ? std::next(it) : drifting.erase(it);
        }
        const auto mateAwake = [&](BodyId aId) {
            const auto it = touching.find(aId);
            return it != touching.end() && std::ranges::any_of(it->second, [&](BodyId aMate) {
                       return !placedNow.contains(aMate) && !onPlace.contains(aMate) && scene.reads.contains(aMate) &&
                              At(aMate).awake;
                   });
        };
        for (const auto& command : aCommands)
        {
            if (const auto pile = piles.find(command.id); pile != piles.end() && command.write == BodyWrite::Steer)
                steered.insert(pile->second);
            if (command.write == BodyWrite::Place)
                placed.insert(command.id);
            if (command.group != BodyGroup::Original)
                groups[command.id] = command.group;
            auto& read = At(command.id);
            writes.push_back(command);
            if (command.followNode)
                read.nodeBehind = false;
            if (command.release && read.held)
            {
                ++releases;
                read.held = false;
            }
            if (command.knock == KnockStep::Knock)
            {
                Add(command.id, read.sample.root.x, BodyPhase::Down);
                if (knockUpdates)
                    limp[command.id] = {};
                if (knock)
                    (*knock)[command.id.subject] = 2;
            }
            if (command.knock == KnockStep::Rise)
            {
                read.sample.phase = BodyPhase::Rising;
                if (knock)
                    (*knock)[command.id.subject] = 5;
            }
            if (command.write == BodyWrite::Place || command.write == BodyWrite::PlaceAsleep)
            {
                if (read.sample.phase == BodyPhase::Dead && read.sample.parts.size() == command.parts.size())
                    for (size_t i = 0; i < command.parts.size(); ++i)
                    {
                        const auto& from = read.sample.parts[i].position;
                        const auto& to = command.parts[i].position;
                        stray = std::max(stray, std::hypot(to.x - from.x, to.y - from.y, to.z - from.z));
                    }
                read.sample.parts = command.parts;
                read.sample.root = command.root;
                read.awake = true;
                if (shove != 0 && mateAwake(command.id) && !read.sample.parts.empty())
                    drifting[command.id] = shove;
                else
                    drifting.erase(command.id);
                onPlace.insert(command.id);
                if (const auto it = touching.find(command.id); it != touching.end())
                    for (const auto mate : it->second)
                        if (scene.reads.contains(mate))
                            At(mate).awake = true;
            }
            if (command.write == BodyWrite::Steer)
            {
                // Only the driver's graph pass consumes a staged bone correction.
                if (command.id.life != LifeId{} && graphPaused)
                    continue;
                // One Havok step. Its duration is independent of the network clock.
                REQUIRE(read.sample.parts.size() == command.parts.size());
                for (size_t i = 0; i < command.parts.size(); ++i)
                {
                    auto& p = read.sample.parts[i];
                    const auto& goal = command.parts[i];
                    p.position.x += goal.linear.x * seconds;
                    p.position.y += goal.linear.y * seconds;
                    p.position.z += goal.linear.z * seconds;
                    // A ragdoll's limb turns at the written speed. Loose objects still take the goal's turn at once.
                    p.rotation = command.id.life == LifeId{} ? goal.rotation
                                                             : Turned(p.rotation, goal.angular, seconds);
                }
                read.awake = true;
                onPlace.erase(command.id);
            }
            if (command.write != BodyWrite::None)
                FollowCell(read);
            if (command.followNode || command.write == BodyWrite::Place || command.write == BodyWrite::PlaceAsleep)
                nodes[command.id] = read.sample.parts.front();
            if (const auto island = islands.find(command.id);
                island != islands.end() && mateDrifts != 0 &&
                (command.write == BodyWrite::Place || command.write == BodyWrite::PlaceAsleep))
            {
                for (const auto& [mate, other] : islands)
                    if (mate != command.id && other == island->second && scene.reads.at(mate).sample.parts.size() > 1)
                        scene.reads.at(mate).sample.parts.back().rotation = {std::sin(mateSettle / 2), 0, 0,
                                                                             std::cos(mateSettle / 2)};
                if (mateDrifts > 0)
                    --mateDrifts;
            }
            if (command.write == BodyWrite::Sleep || command.write == BodyWrite::PlaceAsleep)
            {
                const auto it = islandNeighbors.find(command.id);
                const bool blocked = it != islandNeighbors.end() &&
                                     std::ranges::any_of(it->second, [](const IslandNeighbor& aOther) {
                                         return !StillToSleep(aOther.motion, aOther.speed, aOther.turn);
                                     });
                read.awake = neighborMoving || drifting.contains(command.id) || blocked;
            }
            // Awake after the write (a sleep the island refused too), the joints settle it.
            if (const auto it = jointSettle.find(command.id);
                it != jointSettle.end() && read.sample.parts.size() > 1 && read.awake &&
                (command.write == BodyWrite::Place || command.write == BodyWrite::Steer ||
                 command.write == BodyWrite::PlaceAsleep))
                read.sample.parts.back().rotation = {std::sin(it->second / 2), 0, 0, std::cos(it->second / 2)};
            if (const auto it = contactTurn.find(command.id);
                it != contactTurn.end() && read.awake &&
                (command.write == BodyWrite::Place || command.write == BodyWrite::Steer))
                read.sample.parts.front().rotation = {std::sin(it->second / 2), 0, 0, std::cos(it->second / 2)};
        }
        for (const auto& [id, below] : restsOn)
        {
            const auto written = std::ranges::any_of(aCommands, [&](const BodyCommand& aCommand) {
                return aCommand.id == id && aCommand.write != BodyWrite::None;
            });
            const auto played = [&](BodyId aBody) {
                const auto it = groups.find(aBody);
                return it != groups.end() && it->second == BodyGroup::Played;
            };
            auto& read = At(id);
            if (written || !read.awake || read.sample.parts.empty() || !played(id) || !played(below))
                continue;
            auto& part = read.sample.parts.front();
            part.linear.z -= gravity * seconds;
            part.position.z += part.linear.z * seconds;
            read.sample.root.z = part.position.z;
            onPlace.erase(id);
        }
        for (const auto& [id, valley] : rollValley)
        {
            if (!scene.reads.contains(id))
                continue;
            auto& read = At(id);
            if (!read.awake || read.sample.parts.empty())
                continue;
            auto& part = read.sample.parts.front();
            const float delta = valley - part.position.x;
            const float step = std::abs(delta) <= rollStep ? delta : std::copysign(rollStep, delta);
            part.position.x += step;
            read.sample.root.x = part.position.x;
            onPlace.erase(id);
            if (std::abs(valley - part.position.x) <= 0.01f)
            {
                part.linear.x = 0;
                read.awake = false;
            }
            else
                part.linear.x = step / seconds;
        }
        for (const auto& [id, pile] : piles)
            if (steered.contains(pile))
                At(id).awake = true;
            else if (!placed.contains(id))
                At(id).awake = false;
        UpdateKnocks(aCommands);
    }
    [[nodiscard]] uint64_t ModelOf(SubjectId aId) const override
    {
        const BodyId id{aId};
        return !unloaded.contains(id) && scene.reads.contains(id) ? scene.reads.at(id).model : 0;
    }
    // A keyframed body has no dynamic part to read; its reference's place is root and parts here, its part nodes in
    // partNodes (SetMotionType 77866 leaves a node where a dynamic fall wrote it).
    [[nodiscard]] std::optional<KeyframedPose> KeyframedPlace(SubjectId aObject) const override
    {
        const BodyId id{aObject};
        if (unloaded.contains(id) || !keyframed.contains(id) || !scene.reads.contains(id))
            return {};
        const auto& root = scene.reads.at(id).sample.root;
        const auto nodes = partNodes.find(id);
        return KeyframedPose{ObjectPose{static_cast<uint32_t>(static_cast<uint64_t>(root.cell)), {root.x, root.y, root.z},
                                        {root.pitch, 0, root.yaw}},
                             nodes == partNodes.end() ? std::vector<PartPlace>{} : nodes->second};
    }
    std::map<BodyId, std::vector<PartPlace>> partNodes;
    bool PlaceKeyframed(SubjectId aObject, const KeyframedPose& aPose) override
    {
        if (!KeyframedPlace(aObject))
            return false;
        if (const auto nodes = partNodes.find(BodyId{aObject});
            nodes != partNodes.end() && !aPose.parts.empty() && nodes->second.size() == aPose.parts.size())
            nodes->second = aPose.parts;
        const auto& aPlace = aPose.place;
        auto& seen = At(BodyId{aObject});
        seen.sample.root.x = aPlace.position[0];
        seen.sample.root.y = aPlace.position[1];
        seen.sample.root.z = aPlace.position[2];
        for (auto& part : seen.sample.parts)
            part.position = {aPlace.position[0], aPlace.position[1], aPlace.position[2]};
        // 22053 and 22054 raise CHANGE_REFR_MOVE: the change funnel sees a placed reference.
        seen.placed = seen.changed = true;
        ++keyframedPlaces;
        return true;
    }
    int keyframedPlaces{};
    bool SetMotion(const BodySetting& aSetting) override
    {
        if (unloaded.contains({aSetting.object}))
            return false;
        applied[aSetting.object] = aSetting;
        if (aSetting.motion == 4)
            keyframed.insert({aSetting.object});
        else
            keyframed.erase(BodyId{aSetting.object});
        return true;
    }
    void Clear(bool) override
    {
        ++clears;
    }
    [[nodiscard]] auto Count(BodyWrite aWrite) const
    {
        return std::ranges::count(writes, aWrite, &BodyCommand::write);
    }
};

struct BodyGame
{
    PlayerId player;
    ActorLife body;
    FakeInventory items;
    FakeCopies actors;
    FakeBodies native;
    FakeWorld objects;
    FakeSave files{items, actors};
    FakePlayback playback{actors};
    FixtureGame game;
    BodyGame(PlayerId aPlayer, ActorLife aBody, bool aMovement = false, bool aAnimation = false)
        : player(aPlayer), body(aBody),
          game(world, aPlayer, ana, aBody, {.inventory = items, .copies = &actors,
                .movement = aMovement ? &playback : nullptr, .animation = aAnimation ? &playback : nullptr,
                .saves = &files, .physics = &native, .objects = &objects})
    {
        files.motions = &native.applied;
        files.bodies = &native.scene;
        items.objects[bucket.subject] = true;
        items.stacks[bucket.subject] = {plainMug, 1};
        native.Add(bucket);
        native.Add(saucer);
    }
    [[nodiscard]] bool Has(BodyId aId = bucket) const
    {
        return game.Physics().Current(aId) != nullptr;
    }
    [[nodiscard]] BodyTrack Track(BodyId aId = bucket) const
    {
        const auto* track = game.Physics().Current(aId);
        REQUIRE(track);
        return *track;
    }
};

struct BodyGames
{
    BodyGame home{ana, first}, away{ben, second}, observer{cy, third};
    FixtureGame& host = home.game;
    uint64_t now{1000};
    bool dropMotion{};
    bool checkPhase{};
    bool left{};
    bool joined{};
    bool twice{};
    int lost{};
    int awayLag{}; // frames the guest's packets take to reach the host
    std::deque<std::vector<Packet>> inFlight;

    explicit BodyGames(bool aMovement = false, bool aGuestMovement = false, bool aAnimation = false)
        : home(ana, first, aMovement, aAnimation), away(ben, second, aGuestMovement, aAnimation)
    {
        if (aAnimation)
            away.native.knock = &away.playback.knock;
        home.files.OpenHost(host);
        REQUIRE(host.Join(ben, {second}));
        host.HostItems()->Place({bucket.subject, plainMug, true});
        Frame(5);
    }
    void JoinObserver()
    {
        REQUIRE(host.Join(cy, {third}));
        joined = true;
    }
    void Receive(BodyGame& aSender)
    {
        auto packets = aSender.game.Outgoing();
        if (&aSender == &away && awayLag > 0)
        {
            inFlight.push_back(std::move(packets));
            if (inFlight.size() <= static_cast<size_t>(awayLag))
                return;
            packets = std::move(inFlight.front());
            inFlight.pop_front();
        }
        for (auto& packet : packets)
            if (!packet.reliable && dropMotion)
                ++lost;
            else
                host.Bind(aSender.player).Receive(std::move(packet.bytes));
    }
    void Update(BodyGame& aGame)
    {
        const auto bodies = aGame.native.writes.size();
        const auto hands = aGame.items.placements;
        aGame.game.UpdateAt(now);
        if (checkPhase)
        {
            CHECK(aGame.native.writes.size() == bodies);
            CHECK(aGame.items.placements == hands);
        }
    }
    void Frame(int aCount = 1)
    {
        for (int i = 0; i < aCount; ++i)
        {
            if (!left)
                Receive(away);
            if (joined)
                Receive(observer);
            Update(home);
            for (auto& packet : host.Outgoing())
            {
                if (!packet.reliable && dropMotion)
                    ++lost;
                else
                {
                    const auto& to = (packet.destination == ben ? away : observer).game;
                    if (twice && packet.reliable) // A notice sent again, as a join's image re-sends a grip.
                        to.Bind(ana).Receive(packet.bytes);
                    to.Bind(ana).Receive(std::move(packet.bytes));
                }
            }
            if (!left)
                Update(away);
            if (joined)
                Update(observer);
            host.BetweenFrames();
            if (!left)
                away.game.BetweenFrames();
            if (joined)
                observer.game.BetweenFrames();
            now += 33;
        }
    }
    void Fall(bool aDead)
    {
        auto npc = Dressed(guard);
        npc.state.dead = aDead;
        host.Actors().Report(npc);
        Frame(6);
        const auto phase = aDead ? BodyPhase::Dead : BodyPhase::Down;
        home.native.Add(fallen, 150, phase).awake = true;
        away.native.Add(fallen, 12, aDead ? phase : BodyPhase::Standing);
        Frame(6);
    }
};
} // namespace Coop::Tests
