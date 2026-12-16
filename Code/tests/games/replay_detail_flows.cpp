#include <algorithm>
#include <bit>
#include <cmath>
#include <copy/rules/Representation.h>
#include <fake/PlaybackGames.h>
#include <format>
#include <random>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
void Update(GraphRecorder& aGraph, uint64_t aTick, float aStep, GraphVariables aVariables = {},
            std::vector<NodePick> aPicks = {})
{
    aGraph.BeginUpdate(aTick, aStep, std::move(aVariables), aGraph.WantsPoint() ? std::optional(Loop()) : std::nullopt);
    aGraph.EndUpdate(std::move(aPicks));
    aGraph.Generate();
}
} // namespace

TEST_CASE_METHOD(PlaybackGames, "A walking player advances a bone every viewer frame at independent frame rates",
                 "[animation][graph-pace][copy-clock][copies][req:features/animation:R4]")
{
    host.Actors().Report(Dressed(first));
    Frames(8);
    home.recorder = std::make_unique<GraphRecorder>(home.local.at(first.actor));
    const auto run = [&](double aHostMin, double aHostMax, double aGuestMin, double aGuestMax) {
        std::mt19937 random(23); // NOLINT(bugprone-random-generator-seed): replay identical jitter
        std::uniform_real_distribution<double> owner(aHostMin, aHostMax), viewer(aGuestMin, aGuestMax);
        double hostAt{}, guestAt{};
        double hostMs = owner(random), guestMs = viewer(random);
        std::optional<float> last;
        int measured{}, uneven{};
        while (guestAt < 6000)
        {
            if (hostAt + hostMs <= guestAt + guestMs)
            {
                hostAt += hostMs;
                const auto tick = now + static_cast<uint64_t>(hostAt);
                Update(*home.recorder, tick, static_cast<float>(hostMs / 1000.0));
                for (auto& packet : guest.Outgoing())
                    host.Bind(ben).Receive(std::move(packet.bytes));
                host.UpdateAt(tick);
                host.BetweenFrames();
                hostMs = owner(random);
                continue;
            }
            guestAt += guestMs;
            for (auto& packet : host.Outgoing())
                guest.Bind(ana).Receive(std::move(packet.bytes));
            guest.UpdateAt(now + static_cast<uint64_t>(guestAt));
            guest.BetweenFrames();
            if (guestAt > 1000)
            {
                const auto x = away.skeletons.at(first.actor).bone.translation[0];
                if (last)
                {
                    ++measured;
                    if (std::abs((x - *last) - guestMs) > 0.5 * guestMs)
                        ++uneven;
                }
                last = x;
            }
            guestMs = viewer(random);
        }
        REQUIRE(measured > 150);
        CHECK(uneven <= measured / 50);
    };
    SECTION("Both games jitter")
    {
        run(16.5, 24.0, 16.5, 24.0);
    }
    SECTION("The guest runs at 60 Hz and the host at 50")
    {
        run(19.9, 20.1, 16.6, 16.8);
    }
}

TEST_CASE_METHOD(PlaybackGames, "A fallen copy still follows its bodies between owner graph updates",
                 "[animation][physics][ragdoll-passes][req:features/animation:R4]")
{
    home.recorder = std::make_unique<GraphRecorder>(source);
    Update(*home.recorder, 860, .02f);
    Frames(3);
    REQUIRE(away.steps.size() == 1);
    auto& skeleton = away.skeletons.at(guard.actor);
    skeleton.ragdoll = true;
    for (int frame = 0; frame < 5; ++frame)
    {
        now += 5;
        Frame();
        CHECK(skeleton.listedForPhysics);
        CHECK(away.steps.size() == 1);
    }
    skeleton.ragdoll = false;
    now += 5;
    Frame();
    CHECK_FALSE(skeleton.listedForPhysics);
}

TEST_CASE_METHOD(PlaybackGames, "Every generate in a catch-up job contributes a pose to the next quiet frame",
                 "[animation][pose-blend][req:features/animation:R4]")
{
    home.recorder = std::make_unique<GraphRecorder>(source);
    for (uint64_t tick = 860; tick <= 940; tick += 20)
        Update(*home.recorder, tick, .02f);
    Frames(3);
    REQUIRE(away.steps.size() == 5);
    const auto& bone = away.skeletons.at(guard.actor).bone;
    const auto shown = bone.translation[0];
    CHECK(shown > 60.f);
    CHECK(shown < 80.f);
    now += 5;
    Frame();
    CHECK(away.steps.size() == 5);
    CHECK(bone.translation[0] == Approx(shown + 5.f).margin(1.0));
}

namespace
{
struct Reading
{
    double Ms{};
    std::string State;
    std::string Input;
};

std::string FirstGraphDifference(const std::vector<Reading>& acOwner, const std::vector<Reading>& acCopy)
{
    size_t sameTimeCopy = 0; // the copy's entries so far at its current time: matched one to one with its owner's
    // From its first sync point on (its stream's start), if it has one: before, it ran on its own.
    const auto cStart = std::ranges::find(acCopy, std::string("sync point"), &Reading::Input);
    const size_t cFirst = cStart == acCopy.end() ? 0 : size_t(cStart - acCopy.begin());
    size_t compared = 0;
    for (size_t i = cFirst; i < acCopy.size(); ++i)
    {
        const auto& cCopy = acCopy[i];
        // Off its stream (before a new sync point, after a gap or a new graph) it runs on its own: by design.
        if (cCopy.Input.starts_with("own ") || cCopy.Input == "reload")
            continue;
        sameTimeCopy = i > cFirst && acCopy[i - 1].Ms == cCopy.Ms ? sameTimeCopy + 1 : 0;
        // The first owner entry past the copy's time (a copy's time goes back when it loads an older point).
        const size_t owner =
            size_t(std::upper_bound(acOwner.begin(), acOwner.end(), cCopy.Ms,
                                    [](double aMs, const Reading& acEntry) { return aMs < acEntry.Ms; }) -
                   acOwner.begin());
        size_t first = owner; // owner entries [first, owner) are at the copy's time: the n-th matches the copy's n-th
        while (first > 0 && acOwner[first - 1].Ms == cCopy.Ms)
            --first;
        if (owner == 0)
            continue; // before its owner's history
        const size_t cAt = sameTimeCopy < owner - first ? first + sameTimeCopy : owner - 1;
        const auto& cOwner = acOwner[cAt];
        ++compared;
        if (cOwner.State == cCopy.State)
            continue;
        std::string inputs;
        for (size_t j = i >= 4 ? i - 4 : 0; j <= i; ++j)
            inputs += std::format("{}{} at {:.1f}", inputs.empty() ? "" : ", ", acCopy[j].Input, acCopy[j].Ms);
        std::string ownerInputs;
        for (size_t j = cAt >= 5 ? cAt - 5 : 0; j < std::min(cAt + 1, acOwner.size()); ++j)
            ownerInputs +=
                std::format("{}{} at {:.1f}", ownerInputs.empty() ? "" : ", ", acOwner[j].Input, acOwner[j].Ms);
        return std::format("at owner time {:.1f} ms the copy is in {} after {}, its owner in {} after {}", cCopy.Ms,
                           cCopy.State, inputs, cOwner.State, ownerInputs);
    }
    return compared ? std::string{} : std::string("nothing compared: the copy's graph never ran on its owner's stream");
}

// The wolf’s exit reads iSyncTurnState and iSyncIdleLocomotion at the end of its clip.
// The owner's refused stop still changes both integers. A later sniff changes neither.
struct Turn
{
    std::string state{"Standing"};
    std::vector<Reading> history;
    uint32_t readAtStart{};
    uint32_t readAtEnd{};
    int turns{};
    double elapsed{};
    double length{1000};

    void Input(const GraphInput& aInput)
    {
        if (aInput.kind == GraphOperation::Generate)
            return;
        const auto& words = aInput.variables.words;
        REQUIRE(words.size() >= 2);
        if (aInput.kind == GraphOperation::Update)
        {
            elapsed += aInput.step * 1000.0;
            if (state == "CannedTurn" && elapsed >= length)
            {
                readAtEnd = words[0];
                if (words[1] <= 1)
                    state = readAtEnd == 1 ? "StandingIdle" : "LoopingTurnRight";
                ++turns;
            }
            history.push_back({static_cast<double>(aInput.tick), state, "update"});
            return;
        }
        REQUIRE_FALSE(history.empty());
        if (aInput.event == 10)
        {
            readAtStart = words[0];
            state = "CannedTurn";
            elapsed = 0;
        }
        history.push_back({history.back().Ms, state, "event"});
    }
};
} // namespace

TEST_CASE("The live graph check compares a copy with its owner at the same owner time",
          "[animation][replay-start][req:features/animation:R3]")
{
    using E = Reading;
    const std::vector<E> cOwner{
        {1, "A", "update"}, {2, "A", "update"}, {2, "B", "event go"}, {3, "B", "update"}, {4, "C", "update"}};
    // From a sync point at 2, the same inputs: the update and the event at 2 matched in their order.
    CHECK(FirstGraphDifference(cOwner, {{2, "A", "load"}, {2, "B", "event go"}, {3, "B", "update"}, {4, "C", "update"}})
              .empty());
    // Before its first sync point it ran on its own (the old paths): from there on, compared.
    CHECK(FirstGraphDifference(
              cOwner,
              {{0, "A", "load"}, {3, "A", "update"}, {2, "A", "sync point"}, {2, "B", "event go"}, {3, "B", "update"}})
              .empty());
    // Behind its owner: what it has run so far agrees.
    CHECK(FirstGraphDifference(cOwner, {{2, "A", "load"}, {2, "B", "event go"}}).empty());
    // Its event a step late.
    CHECK(FirstGraphDifference(cOwner, {{2, "A", "load"}, {3, "A", "update"}, {3, "B", "event go"}})
              .starts_with("at owner time 3.0 ms the copy is in A"));
    // Never on its owner's stream: nothing to compare is no pass.
    CHECK(FirstGraphDifference(cOwner, {{0, "A", "load"}, {1, "A", "own update"}}).starts_with("nothing compared"));
    // A different pick.
    CHECK(FirstGraphDifference(cOwner, {{2, "A", "load"}, {2, "B", "event go"}, {3, "B", "update"}, {4, "D", "update"}})
              .contains("its owner in C"));
}

TEST_CASE_METHOD(PlaybackGames, "Canned turns finish on the owner's exit integers through delay and a graph pause",
                 "[animation][replay-time][req:features/animation:R3][req:features/animation:R4]")
{
    auto sample = Start();
    Turn owner, copy;
    unsigned batch = 1;
    bool pause{}, steer{};
    SECTION("A refused stop followed by a sniff")
    {
    }
    SECTION("Two turns in delayed batches")
    {
        batch = 8;
    }
    SECTION("A paused graph resumes after 800 ms")
    {
        pause = true;
    }
    SECTION("Playback slows after combat")
    {
        steer = true;
    }
    SECTION("A distant owner plays its full 1267 ms turn")
    {
        owner.length = copy.length = 1267;
    }

    home.recorder = std::make_unique<GraphRecorder>(source);
    auto& graph = *home.recorder;
    away.onInput = [&](ActorLife, const GraphInput& aInput) { copy.Input(aInput); };
    GraphVariables words{{0, 2}};
    uint64_t tick = 900;
    const auto step = [&] {
        owner.Input({GraphOperation::Update, tick, .025f, 0, words});
        Update(graph, tick, .025f, words);
        tick += 25;
    };
    const auto send = [&](uint16_t aEvent) {
        graph.Event(aEvent, words);
        owner.Input({GraphOperation::Event, 0, 0, aEvent, words});
    };
    step();
    Frames(3);
    REQUIRE(away.restores.size() == 1);
    const auto initialDelay = now - guest.Movement().Playback();
    for (int turn = 1; turn <= 2; ++turn)
    {
        words.words = {0, 2};
        send(10);
        for (unsigned i = 1; i <= 64; ++i)
        {
            if (owner.elapsed + 25 >= owner.length)
                words.words = {1, 0};
            if (i == 42 && owner.length == 1000)
                send(11);
            step();
            if (i % batch)
                continue;
            now = tick + 75;
            if (steer && i == 10)
            {
                sample.tick = tick - 100;
                sample.place.x = 10;
                host.Movement().Report({sample, {}});
            }
            if (pause && i == 12)
                away.deferGraph = true;
            Frames(2);
            if (pause && i == 44)
            {
                REQUIRE(copy.state == "CannedTurn");
                const auto job = away.scheduled.lock();
                REQUIRE(job);
                away.deferGraph = false;
                REQUIRE(job->Execute(awayActors.actors.at(guard.actor).key, away) == GraphResult::Applied);
            }
        }
        REQUIRE(copy.turns == turn);
        CHECK(copy.readAtStart == 0);
        CHECK(copy.readAtEnd == 1);
        CHECK(copy.state == "StandingIdle");
        CHECK(FirstGraphDifference(owner.history, copy.history).empty());
        if (steer && turn == 1)
            CHECK(now - guest.Movement().Playback() > initialDelay);
    }
    now += 400;
    Frames(3);
    CHECK(copy.history.size() == owner.history.size());
    REQUIRE_FALSE(away.steps.empty());
    CHECK(*std::ranges::max_element(away.steps) < .1f);
    CHECK(away.restores.size() == 1);
}

TEST_CASE_METHOD(PlaybackGames, "The block event sees the pressed integer even when the step carries release",
                 "[animation][replay-time][req:features/animation:R3]")
{
    home.recorder = std::make_unique<GraphRecorder>(source);
    auto& graph = *home.recorder;
    GraphVariables words{{0, 2, 1, 0}};
    Update(graph, 900, .01f, words);
    graph.Event(65, words);
    Frames(3);
    REQUIRE(away.events.empty());
    words.words[2] = 0;
    Update(graph, 915, .015f, words);
    Frames(3);
    REQUIRE(away.events.size() == 1);
    CHECK(away.events.front().first == 65);
    CHECK(away.events.front().second.words.at(2) == 1);
    CHECK(away.graphs.at(guard.actor).variables.words.at(2) == 0);
}

TEST_CASE_METHOD(PlaybackGames, "A quick turn and a damped walk read the owner's heading on every generate",
                 "[animation][replay-time][req:features/animation:R3][req:features/animation:R4]")
{
    home.recorder = std::make_unique<GraphRecorder>(source);
    auto& graph = *home.recorder;
    float delta{}, damped{};
    int passes{}, rightAt{};
    bool fast{};
    away.onInput = [&](ActorLife, const GraphInput& aInput) {
        if (aInput.kind == GraphOperation::Update)
            delta = std::bit_cast<float>(aInput.variables.words.at(0));
        if (aInput.kind == GraphOperation::Event)
            fast = delta >= 2.f;
        if (aInput.kind == GraphOperation::Generate)
        {
            ++passes;
            damped += std::clamp(delta - damped, -.2f, .2f);
            if (!rightAt && damped >= .9f)
                rightAt = passes;
        }
    };
    const GraphVariables turn{{std::bit_cast<uint32_t>(3.f)}};
    Update(graph, 825, .02f, turn);
    graph.Event(48, turn);
    for (uint64_t tick = 845; tick <= 925; tick += 20)
        Update(graph, tick, .02f, turn);
    Frames(3);
    CHECK(fast);
    CHECK(passes == 6);
    CHECK(rightAt == 5);
}

namespace
{
struct BodyPose
{
    float head{}, pelvis{}, floorGap{};
};

struct BodyReading
{
    BodyPose current, drawn;
    bool visible{true};

    void Render(BodyPose aPose)
    {
        current = aPose;
        if (visible)
            drawn = aPose;
    }
    void Look(bool aVisible)
    {
        visible = aVisible;
        Render(current);
    }
};

struct ActorCheck : PlaybackGames
{
    ActorReport owner{Dressed(guard)};
    BodyReading original, shown;
    uint16_t event{};

    ActorCheck()
    {
        owner.looks.name = "Onmund";
        host.Actors().Report(owner);
        Frames(8);
        Point(Loop());
        away.onInput = [&](ActorLife aBody, const GraphInput& aInput) {
            if (aBody == guard && aInput.kind == GraphOperation::Event)
                event = aInput.event;
        };
    }

    void Gesture()
    {
        home.Emit(source, {Loop().next, {Event(53), StepAt(920), {GraphOperation::Generate}}});
        Frames(3);
        REQUIRE(event == 53);
    }

    [[nodiscard]] std::vector<std::string_view> Differences()
    {
        std::vector<std::string_view> fields;
        const auto& copy = awayActors.actors.at(guard.actor);
        if (owner.looks.name != copy.looks.name)
            fields.push_back("name");
        if (owner.state.magicka != copy.state.magicka)
            fields.push_back("magicka");
        if (NeedsDraw(copy, owner.state))
            fields.push_back("weapon_state");
        if (event != 53)
            fields.push_back("animation");
        // Skyrim can advance a graph while retaining the last visible head and pelvis.
        if (original.visible && shown.visible)
        {
            if (std::abs(original.drawn.head - shown.drawn.head) > 20.f)
                fields.push_back("pose.head");
            if (std::abs(original.drawn.pelvis - shown.drawn.pelvis) > 20.f)
                fields.push_back("pose.pelvis");
            if (std::abs(original.drawn.floorGap - shown.drawn.floorGap) > 20.f)
                fields.push_back("pose.floor_gap");
        }
        return fields;
    }
};
} // namespace

TEST_CASE_METHOD(ActorCheck, "An NPC gesture exposes copy faults before the next correction",
                 "[copies][desync-checks][animation][req:general/same-on-every-game:R4]")
{
    Gesture();
    original.Render({83.1f, 50.5f, -1.4f});
    shown.Render(original.current);
    REQUIRE(Differences().empty());
    const std::string_view fault =
        GENERATE("animation", "name", "magicka", "weapon_state", "pose.head", "pose.pelvis", "pose.floor_gap");
    auto& copy = awayActors.actors.at(guard.actor);
    if (fault == "animation")
        event = 0;
    else if (fault == "name")
        copy.looks.name = "Bandit Outlaw";
    else if (fault == "magicka")
        copy.state.magicka.current -= 30.f;
    else if (fault == "weapon_state")
        copy.weaponChanging = true;
    else if (fault == "pose.head")
        shown.drawn.head = 122.2f;
    else if (fault == "pose.pelvis")
        shown.drawn.pelvis += 21.f;
    else
        shown.drawn.floorGap += 21.f;
    CHECK(Differences() == std::vector<std::string_view>{fault});
}

TEST_CASE_METHOD(ActorCheck, "Culling leaves old bones while a landing still reaches the NPC graph",
                 "[copies][animation][culled-pose][req:features/animation:R1]")
{
    const BodyPose landing{88.f, 52.f, -1.4f}, standing{124.f, 71.f, 0.f};
    auto& hidden = GENERATE(true, false) ? original : shown;
    hidden.Render(landing);
    hidden.Look(false);
    Gesture();
    original.Render(standing);
    shown.Render(standing);
    REQUIRE(hidden.drawn.head == landing.head);
    CHECK(away.graphs.at(guard.actor).tick == 920);
    CHECK(Differences().empty());
    event = 0;
    CHECK(Differences() == std::vector<std::string_view>{"animation"});
    event = 53;
    hidden.Look(true);
    CHECK(hidden.drawn.head == standing.head);
    CHECK(Differences().empty());
}
