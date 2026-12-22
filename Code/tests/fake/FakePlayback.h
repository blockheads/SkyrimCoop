#pragma once
#include <algorithm>
#include <animation/AnimationPort.h>
#include <animation/GraphExchange.h>
#include <animation/PoseExchange.h>
#include <cmath>
#include <core/PlacementPort.h>
#include <deque>
#include <fake/FakeCopies.h>
#include <functional>
#include <map>
#include <mounts/CopyExitExchange.h>
#include <movement/MovementPort.h>
#include <set>
#include <utility>

namespace Coop::Tests
{
struct FakePlayback final : MovementPort, AnimationPort, GraphTarget
{
    explicit FakePlayback(FakeCopies& aCopies) : copies(aCopies)
    {
    }
    FakeCopies& copies;
    // BSTimer +0x1C can be steady when the elapsed time between callbacks is uneven (68244).
    float frameSeconds{};
    [[nodiscard]] float FrameSeconds() const override
    {
        return frameSeconds;
    }
    std::optional<Location> player;
    bool deferPlacement{};
    bool unreachable{};
    int placements{};
    [[nodiscard]] PlacementPort::Result PlacePlayer(const Location& aTarget) override
    {
        if (unreachable)
            return PlacementPort::Result::Unavailable;
        ++placements;
        if (!deferPlacement)
            player = aTarget;
        return PlacementPort::Result::Issued;
    }
    [[nodiscard]] std::optional<Location> ReadPlayerPlace() const override
    {
        return player;
    }
    std::map<uint32_t, Location> locations;
    // Skyrim moves a high flyer into its worldspace's sky cell (20543), a generated cell whose grid is never set.
    // under: the cell this game's map has at the flyer's grid, if any (13641).
    struct SkyCell
    {
        CellName sky;
        std::optional<CellName> under;
    };
    std::map<uint32_t, SkyCell> flying;
    std::vector<ActorSource> sources;
    [[nodiscard]] std::optional<Location> ReadLocation(const ActorSource& aSource) const override
    {
        if (!aSource.handle)
            return player;
        const auto it = locations.find(aSource.handle);
        if (it == locations.end())
            return {};
        auto place = it->second;
        // The adapter's PlaceKey, as it reads an actor in the sky cell.
        if (const auto sky = flying.find(aSource.handle); sky != flying.end())
            place.cell = NamePlace(sky->second.sky, true, sky->second.under ? &*sky->second.under : nullptr, place.x, place.y);
        return place;
    }
    std::map<SubjectId, ActorKey> local;
    std::map<SubjectId, Location> positions;
    std::map<SubjectId, Location> targets;
    // Actors with a controller take the requested step. A zero translation leaves them in place.
    std::map<SubjectId, LocalStep> controllerSteps;
    std::set<SubjectId> sliding;
    std::map<SubjectId, float> floor;
    // This game's highest ground under a body's footprint (GroundUnder); a grounded step stands on it unless `floor`
    // says otherwise. A body placed under it is pushed out at the 50 m/s cap (79188) in the next physics step.
    static constexpr float kThrowSpeed = 3500.f;
    std::map<SubjectId, float> ground;
    std::map<SubjectId, float> sunk;
    std::vector<float> throws;
    [[nodiscard]] std::optional<float> GroundUnder(const ActorKey& aKey, const Location&) const override
    {
        const auto it = ground.find(aKey.body.actor);
        return it != ground.end() && Resolve(aKey.body.actor) == aKey ? std::optional{it->second} : std::nullopt;
    }
    std::map<SubjectId, float> footPlacement;
    std::map<SubjectId, ActorKey> earlyClimbs;
    std::vector<TravelStep> moves;
    std::vector<ActorKey> falls;
    bool waitingForRagdoll{};
    std::map<SubjectId, Location> landings;
    // SetPosition on a ragdolled actor moves its bodies and bones as far (ragdoll-lies-as-host, 23 get-ups).
    std::map<SubjectId, float> carried;
    std::function<void(const ActorKey&)> onLanding;
    // 37618: an actor MoveTo'd into another cell enters high process in the main loop after the plugin's frame hook,
    // `highDelay` frames later when its attach is queued, and is fitted clear of the player: within `fitClear` units
    // of it, it moves that far along x. Unset, it is there at once with its controller.
    float fitClear{};
    int highDelay{};
    std::map<SubjectId, int> enteringHigh; // and without a controller until then
    void UpdateProcessLevels()
    {
        std::erase_if(enteringHigh, [this](auto& aEntry) {
            if (aEntry.second-- > 0)
                return false;
            if (const auto at = positions.find(aEntry.first); at != positions.end() && player &&
                                                        at->second.cell == player->cell &&
                                                        std::hypot(at->second.x - player->x, at->second.y - player->y) <
                                                            fitClear)
                at->second.x = player->x + fitClear;
            return true;
        });
    }
    uint32_t project{73};
    std::optional<GraphPoint> captured;
    std::map<SubjectId, GraphPoint> graphs;
    std::vector<GraphPoint> restores;
    std::map<SubjectId, std::vector<GraphProp>> props;
    // A swing's handler sets the actor's noise for 5 s (37711). UpdateAI counts it down, which a copy does not run.
    static constexpr uint16_t kSwing = 81;
    std::map<SubjectId, ActionNoise> noise;
    void Swing(SubjectId aActor)
    {
        noise[aActor] = {50, 5.f};
    }
    void UpdateAI(SubjectId aActor, float aSeconds);
    // The type of the package in an actor's running slot. A scene's package action (24244) puts its own there
    // The package an interruption put aside in the actor's extra data. A save carries it.
    std::map<SubjectId, uint8_t> stored;
    bool crashed{};
    // An unloading actor's interrupt ends (37474). 39187 puts the stored package back and reads the slot unchecked.
    void EndInterrupt(SubjectId aActor);
    // through 38959, without the package pick (39114).
    static constexpr uint8_t kDoNothing = 27, kScenePackage = 18;
    std::map<SubjectId, uint8_t> running;
    void PutPackage(SubjectId aActor, uint8_t aType);
    std::vector<GraphOperation> operations;
    std::vector<std::pair<uint16_t, GraphVariables>> events;
    std::vector<float> steps;
    struct Skeleton
    {
        PoseTimeline poses;
        PoseBone bone;
        float elapsed{};
        uint64_t playback{};
        bool cleared{};
        bool ragdoll{};
        bool listedForPhysics{};
        int writes{};
        void Present()
        {
            const auto track = std::span(&bone, cleared ? 0 : 1);
            if (poses.Show(playback, std::as_writable_bytes(track)))
                ++writes;
        }
    };
    std::map<SubjectId, Skeleton> skeletons;
    std::vector<NodePick> picks;
    // An actor's own sit state (actorState). Replay writes it through CopyExits, as SkyrimGraph::SetInputs does.
    std::map<SubjectId, uint8_t> sits;
    // Bones still on the horse's layer in its group (40063). Only 39912's leave branch puts them back.
    std::set<SubjectId> saddleBones;
    std::set<SubjectId> distant; // above process level 1
    std::map<SubjectId, uint32_t> cells;
    CopyExits exits;
    int seatLeaves{};
    [[nodiscard]] uint32_t Cell(SubjectId aActor) const
    {
        const auto it = cells.find(aActor);
        return it == cells.end() ? 1 : it->second;
    }
    [[nodiscard]] uint8_t Sit(SubjectId aActor) const
    {
        const auto it = sits.find(aActor);
        return it == sits.end() ? 0 : it->second;
    }
    void WriteSit(const ActorKey& aActor, uint8_t aReplayed)
    {
        const auto id = aActor.body.actor;
        if (exits.Write(aActor, Sit(id), aReplayed, !distant.contains(id), Cell(id)))
            sits[id] = aReplayed;
    }
    // 39912 with 0 and no furniture: its leave branch needs a nonzero sit, and puts the bones back.
    void LeaveSeat(SubjectId aActor)
    {
        if (Sit(aActor) == 0)
            return;
        ++seatLeaves;
        sits[aActor] = 0;
        saddleBones.erase(aActor);
    }
    // An exit clip's end (42835): near, 39912 while the sit is 1-4; offscreen only a plain 0.
    void ExitClipEnds(SubjectId aActor)
    {
        const auto sit = Sit(aActor);
        if (sit == 0 || sit > 4)
            return;
        if (distant.contains(aActor))
            sits[aActor] = 0;
        else
            LeaveSeat(aActor);
    }
    // Optional behaviour-file model. Observe inputs at the engine boundary after delta expansion.
    std::function<void(ActorLife, const GraphInput&)> onInput;
    std::function<void()> beforeWrite;
    std::function<void()> onQueue;
    std::function<void()> onDrain;
    bool synchronous{};
    bool refuse{};
    std::set<std::string> noFiles; // 43621 returns no request for an event without files, and never calls back.
    unsigned attempts{};
    int drains{};
    struct Reader
    {
        uint64_t set{};
        std::atomic<bool> unlocked;
        bool detached{};
    };
    struct Job
    {
        std::shared_ptr<Reader> reader;
        std::string event;
        void Complete(uint64_t aSet) const
        {
            reader->set = aSet;
            reader->unlocked.store(true);
        }
    };
    std::map<uint64_t, std::shared_ptr<Reader>> readers;
    std::deque<Job> jobs;
    // The animation file manager's update (63980): it takes back the finished load, completes every waiting one whose
    // files are in memory, and starts at most one more.
    std::optional<Job> loading;
    std::set<std::string> inMemory;
    void UpdateFiles();
    std::vector<std::string> queued;
    std::vector<std::string> bound;
    std::vector<uint64_t> released;
    // The files a copy has, by holder and slot. An idle whose event finds none is over at once (59263).
    std::map<std::pair<SubjectId, ClipHolder>, std::map<uint8_t, std::string>> clipFiles;
    std::map<uint16_t, std::string> idles;
    std::vector<std::string> skippedIdles;

    [[nodiscard]] std::optional<Controller> ObserveController(WorldId aWorld, ActorLife aBody) const override;
    [[nodiscard]] bool PlaceFallen(const FallenActor& aActor, const Location& aPlace) override;
    void Place(const ActorKey& aKey, const Location& aPlace, bool aArrival) override;
    [[nodiscard]] bool Holds(SubjectId aCell) const override
    {
        return !unloaded.contains(aCell);
    }
    // Generated outdoor keys name their worldspace and grid.
    [[nodiscard]] bool Borders(SubjectId aFrom, SubjectId aTo) const override
    {
        const auto from = static_cast<uint64_t>(aFrom), to = static_cast<uint64_t>(aTo);
        const auto adjacent = [](uint64_t aA, uint64_t aB) {
            return std::abs(static_cast<int16_t>(aA) - static_cast<int16_t>(aB)) <= 1;
        };
        return from != to && from > UINT32_MAX && from >> 32 == to >> 32 && adjacent(from, to) &&
               adjacent(from >> 16, to >> 16) && !unloaded.contains(aFrom) && !unloaded.contains(aTo);
    }
    // Interior forms stay known when their cell is unloaded.
    std::set<SubjectId> interiors;
    [[nodiscard]] bool Indoors(SubjectId aFrom, SubjectId aTo) const override
    {
        return aFrom != aTo && (interiors.contains(aFrom) || interiors.contains(aTo));
    }
    // Cells this game has not loaded: a copy cannot be placed there (CopyDestination finds none).
    std::set<SubjectId> unloaded;
    void SetDriveTargets(std::span<const DriveTarget> aTargets) override;
    [[nodiscard]] std::optional<NativeGraph> ObserveGraph(WorldId aWorld, ActorLife aBody) const override;
    void RequestPoint(const ActorKey& aActor) override;
    // Pre-recorded inputs also let delivery tests supply a gap or an obsolete native registration.
    std::vector<GraphRecording> recordings;
    void Emit(const ActorKey& aKey, GraphPoint aPoint)
    {
        recordings.push_back({aKey, std::move(aPoint)});
    }
    void Emit(const ActorKey& aKey, GraphRun aRun)
    {
        recordings.push_back({aKey, std::move(aRun)});
    }
    bool deferGraph{};
    std::weak_ptr<GraphJob> scheduled;
    std::unique_ptr<GraphRecorder> recorder;
    std::vector<GraphRecording> Collect(WorldId, std::span<const ActorSource> aSources, uint64_t) override
    {
        sources.assign(aSources.begin(), aSources.end());
        return recorder ? recorder->Drain() : std::exchange(recordings, {});
    }
    std::vector<ActorLife> resumed;
    void ResumeNative(WorldId aWorld, ActorLife aBody) override
    {
        if (const auto key = Resolve(aBody.actor); key && key->world == aWorld && key->body == aBody)
            resumed.push_back(aBody);
    }
    void PresentAt(const PlaybackActor& aActor, uint64_t aTick) override;
    void Submit(const PlaybackActor& aActor, std::weak_ptr<GraphJob> aJob) override;
    [[nodiscard]] std::vector<GraphProp> Props(const ActorKey& aActor) const override;
    void Unload(const ActorKey& aActor, uint32_t aForm) override;
    void Hold(const ActorKey& aActor, GraphProp aProp) override;
    bool RestoreGraph(const ActorKey& aActor, const GraphPoint& aPoint) override;
    std::map<uint16_t, GraphEvent> eventNames;
    std::map<SubjectId, uint8_t> knock;
    std::vector<GraphEvent> bodyChanges;
    void FollowBodyEvent(const PlaybackActor& aActor, GraphEvent aEvent) override;
    [[nodiscard]] GraphEvent SendEvent(const ActorKey& aActor, uint16_t aEvent,
                                       const GraphVariables& aVariables) override;
    [[nodiscard]] bool StepGraph(const ActorKey& aActor, const GraphInput& aStep) override;
    [[nodiscard]] bool Generate(const ActorKey& aActor, uint64_t aTick) override;
    [[nodiscard]] std::optional<uint64_t> QueueClips(const ActorKey& aActor, const ClipSet& aClip) override;
    [[nodiscard]] std::optional<uint64_t> PollClips(uint64_t aRequest) override;
    [[nodiscard]] bool BindClips(const ActorKey& aActor, const ClipSet& aClip, ClipHolder aHolder,
                                 uint64_t aSet) override;
    void ReleaseClips(uint64_t aSet) override;
    void StopAnimation() override;
    [[nodiscard]] bool Reap();
    [[nodiscard]] Job TakeJob();

  private:
    [[nodiscard]] std::optional<ActorKey> Resolve(SubjectId aId) const;
    [[nodiscard]] bool Live(const ActorKey& aKey);
};
} // namespace Coop::Tests
