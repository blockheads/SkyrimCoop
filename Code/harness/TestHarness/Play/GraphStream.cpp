#include <Havok/BShkbAnimationGraph.h>
#include <TestHarness/Play/GraphReads.h>
#include <TestHarness/Play/GraphSamples.h>
#include <TestHarness/Play/LocalPlay.h>
#include <adapters/Animation/GraphObserver.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <format>
#include <map>
#include <mutex>

namespace Coop::Native
{
std::atomic<const GraphObserver*> g_graphObserver{};
}

namespace TestHarness::Graphs
{
using namespace Coop;
namespace
{
using Lines = std::vector<std::string>;
using Clock = std::chrono::steady_clock;

bool Enabled()
{
    static const bool enabled = [] {
        const auto* value = std::getenv("SKYRIMCOOP_GRAPH_CHECK");
        return !value || std::string_view(value) != "0";
    }();
    return enabled;
}

// Only a repeated "take" requests the expensive walk of every machine on every update.
std::atomic<Clock::rep> s_until{};

uint64_t Hash(const Lines& aLines)
{
    uint64_t hash = 14695981039346656037ULL;
    for (const auto& line : aLines)
    {
        for (const auto byte : line)
            hash = (hash ^ static_cast<uint8_t>(byte)) * 1099511628211ULL;
        hash = (hash ^ 0xffU) * 1099511628211ULL;
    }
    return hash;
}

bool Capturing()
{
    const auto until = s_until.load(std::memory_order_relaxed);
    return until && Clock::now().time_since_epoch().count() < until;
}

class Track
{
  public:
    Track(std::weak_ptr<const void> aChannel, ActorKey aKey) : channel(std::move(aChannel)), key(aKey)
    {
    }

    // A worker can run several owner steps between two serial drains. The recorder
    // only publishes a completed step after this callback returns.
    void Recorded(const BShkbAnimationGraph& aGraph, uint64_t aTick)
    {
        Sample sample{aTick, States(aGraph)};
        const std::lock_guard guard(m_lock);
        if (m_pending.size() < 64)
            m_pending.push_back(std::move(sample));
        else
            m_overflow = true;
    }

    void Published(std::span<const GraphRecording> aRecords)
    {
        const std::lock_guard guard(m_lock);
        const auto match = MatchSamples(aRecords, m_pending);
        if (!match.last.update)
            return;
        m_owner = true;
        m_cursor = match.last;
        if (match.exact && !m_overflow)
            for (auto& sample : m_pending)
                Remember(sample.update, std::move(sample.states));
        m_pending.clear();
        m_overflow = false;
    }

    void Restored(const GraphCursor& aCursor)
    {
        const std::lock_guard guard(m_lock);
        if (m_cursor.stream != aCursor.stream || aCursor.update < m_cursor.update)
        {
            m_history.clear();
            m_fresh.clear();
        }
        m_cursor = aCursor;
    }

    void Replayed(const BShkbAnimationGraph* apGraph)
    {
        Lines states;
        if (Capturing())
            states = apGraph ? States(*apGraph) : Lines{"missing behavior step"};
        const std::lock_guard guard(m_lock);
        ++m_cursor.update;
        Remember(m_cursor.update, std::move(states));
    }

    uint64_t Update()
    {
        const std::lock_guard guard(m_lock);
        return m_cursor.update;
    }

    Json Read(bool aTake, bool aPlaying)
    {
        const std::lock_guard guard(m_lock);
        if (!m_cursor.stream.generation)
            return nullptr;
        const auto& stream = m_cursor.stream;
        const auto id = static_cast<uint64_t>(stream.body.actor);
        // The Python checker keys comparisons by actor and update. Updates restart on a new graph.
        Json row{{"actor", std::format("{}:{}:{}", id, static_cast<uint32_t>(stream.body.life), stream.generation)},
                 {"session_id", id},
                 {"form", key.form},
                 {"role", m_owner ? "owner" : "copy"},
                 {"on_stream", m_owner || aPlaying},
                 {"last", m_cursor.update}};
        if (aTake)
        {
            row["hashes"] = Json::array();
            for (const auto& [update, hash] : m_fresh)
                row["hashes"].push_back({update, std::format("{:016X}", hash)});
            m_fresh.clear();
        }
        return row;
    }

    Json At(uint64_t aUpdate)
    {
        const std::lock_guard guard(m_lock);
        const auto it = m_history.find(aUpdate);
        if (it == m_history.end())
            return Error("graph update outside captured history");
        return {{"ok", true}, {"states", *it->second}};
    }

    std::weak_ptr<const void> channel;
    ActorKey key;

  private:
    void Remember(uint64_t aUpdate, Lines aStates)
    {
        if (aStates.empty())
            return;
        m_fresh.emplace_back(aUpdate, Hash(aStates));
        if (m_fresh.size() > 512)
            m_fresh.pop_front();
        const auto previous = m_history.empty() ? nullptr : m_history.rbegin()->second;
        if (previous && *previous == aStates)
            m_history[aUpdate] = previous;
        else
            m_history[aUpdate] = std::make_shared<Lines>(std::move(aStates));
        if (m_history.size() > 256)
            m_history.erase(m_history.begin());
    }

    std::mutex m_lock;
    bool m_owner{};
    GraphCursor m_cursor;
    bool m_overflow{};
    std::vector<Sample> m_pending;
    std::deque<std::pair<uint64_t, uint64_t>> m_fresh;
    std::map<uint64_t, std::shared_ptr<const Lines>> m_history;
};

// Only the frame thread visits the form index. Workers use the channel's own recorder or pose history.
// Release the index lock before walking a graph, hashing a sample or entering a track.
std::map<uint32_t, std::weak_ptr<Track>> s_tracks;
std::mutex s_index;
std::map<const void*, std::shared_ptr<Track>> s_channels;
bool s_listening{};

void Created(std::weak_ptr<const void> aChannel, const ActorKey& aKey, const GraphRecorder* apRecorder,
             const PoseTimeline& aPoses)
{
    if (!s_listening)
        return;
    auto track = std::make_shared<Track>(std::move(aChannel), aKey);
    s_tracks[aKey.form] = track;
    const std::lock_guard guard(s_index);
    s_channels[apRecorder ? static_cast<const void*>(apRecorder) : &aPoses] = std::move(track);
}

std::shared_ptr<Track> Find(const void* apSource)
{
    const std::lock_guard guard(s_index);
    const auto it = s_channels.find(apSource);
    return it == s_channels.end() ? nullptr : it->second;
}

void Recorded(const GraphRecorder& aSource, const BShkbAnimationGraph& aGraph, uint64_t aTick)
{
    if (Capturing())
        if (const auto track = Find(&aSource))
            track->Recorded(aGraph, aTick);
}

void Published(const GraphRecorder& aSource, std::span<const GraphRecording> aBatch)
{
    if (!aBatch.empty())
        if (const auto track = Find(&aSource))
            track->Published(aBatch);
}

void Restored(const PoseTimeline& aPoses, const GraphCursor& aCursor)
{
    if (const auto track = Find(&aPoses))
        track->Restored(aCursor);
}

struct Replay
{
    std::shared_ptr<Track> track;
    ReplaySample sample;
};
thread_local std::vector<Replay> s_steps;

void Begin(const PoseTimeline& aPoses)
{
    s_steps.push_back({Find(&aPoses), {}});
}

void Enter(const BShkbAnimationGraph* apCopy, const hkbBehaviorGraph* apGraph)
{
    if (!s_steps.empty())
        s_steps.back().sample.Enter(apCopy && apCopy->behaviorGraph == apGraph);
}

void Leave(const BShkbAnimationGraph* apCopy)
{
    if (!s_steps.empty() && s_steps.back().sample.Leave())
        if (const auto track = s_steps.back().track)
            track->Replayed(apCopy);
}

void End()
{
    if (s_steps.empty())
        return;
    const auto step = std::move(s_steps.back());
    s_steps.pop_back();
    if (step.track && !step.sample.taken)
        step.track->Replayed(nullptr);
}

constexpr Native::GraphObserver kObserver{&Created, &Recorded, &Published, &Restored, &Begin, &Enter, &Leave, &End};

std::shared_ptr<Track> Current(uint32_t aForm)
{
    const auto it = s_tracks.find(aForm);
    const auto track = it == s_tracks.end() ? nullptr : it->second.lock();
    return track && !track->channel.expired() ? track : nullptr;
}
} // namespace

uint64_t GraphUpdate(uint32_t aForm)
{
    const auto track = Current(aForm);
    return track ? track->Update() : 0;
}

void PollStream()
{
    if (!Enabled())
        return;
    if (!s_listening)
    {
        s_listening = true;
        Native::g_graphObserver.store(&kObserver);
    }
    {
        const std::lock_guard guard(s_index);
        std::erase_if(s_channels, [](const auto& aRow) { return aRow.second->channel.expired(); });
    }
    std::erase_if(s_tracks, [](const auto& aRow) { return aRow.second.expired(); });
}

void StopStream()
{
    // Keep the static callbacks paired for workers inside 63587. Close admission and discard both indexes.
    s_listening = false;
    s_until.store(0);
    s_tracks.clear();
    const std::lock_guard guard(s_index);
    s_channels.clear();
}

Json Stream(const Json& aRequest)
{
    if (!Enabled())
        return Error("graph comparison disabled by SKYRIMCOOP_GRAPH_CHECK");
    if (aRequest.contains("restart"))
        return Error("graph_stream is observational; a restart requires a real copy interruption");
    if (aRequest.contains("states_at"))
    {
        const auto& at = aRequest.at("states_at");
        const auto track = Current(at.value("form", 0u));
        return track ? track->At(at.at("update").get<uint64_t>()) : Error("graph channel retired");
    }
    const bool take = aRequest.value("take", false);
    if (take)
        s_until.store((Clock::now() + std::chrono::seconds(3)).time_since_epoch().count());
    const auto played = LocalPlay::Played();
    auto actors = Json::array();
    for (const auto& [form, weak] : s_tracks)
        if (const auto track = weak.lock(); track && !track->channel.expired())
        {
            const bool playing = std::ranges::find(played, track->key, &GraphTime::actor) != played.end();
            auto row = track->Read(take, playing);
            if (!row.is_null())
                actors.push_back(std::move(row));
        }
    Json result{{"ok", true}};
    result["actors"] = std::move(actors);
    return result;
}
} // namespace TestHarness::Graphs
