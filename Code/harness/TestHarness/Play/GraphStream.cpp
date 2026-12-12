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

class Track final : public Native::GraphObserver
{
  public:
    explicit Track(ActorKey aKey) : key(aKey)
    {
    }

    // A worker can run several owner steps between two serial drains. The recorder
    // only publishes a completed step after this callback returns.
    void Recorded(const BShkbAnimationGraph& aGraph, uint64_t aTick) override
    {
        if (!Capturing())
            return;
        Sample sample{aTick, States(aGraph)};
        const std::lock_guard guard(m_lock);
        if (m_pending.size() < 64)
            m_pending.push_back(std::move(sample));
        else
            m_overflow = true;
    }

    void Published(std::span<const GraphRecording> aRecords) override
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

    void Restored(const GraphCursor& aCursor) override
    {
        const std::lock_guard guard(m_lock);
        if (m_cursor.stream != aCursor.stream || aCursor.update < m_cursor.update)
        {
            m_history.clear();
            m_fresh.clear();
        }
        m_cursor = aCursor;
    }

    void Replayed(const BShkbAnimationGraph* apGraph) override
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

    const ActorKey key;

  private:
    static bool Capturing()
    {
        const auto until = s_until.load(std::memory_order_relaxed);
        return until && Clock::now().time_since_epoch().count() < until;
    }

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

// Channels are made and retired on the frame thread. A late job only holds its original track.
std::map<uint32_t, std::weak_ptr<Track>> s_tracks;

std::shared_ptr<Native::GraphObserver> Observe(const ActorKey& aKey)
{
    auto track = std::make_shared<Track>(aKey);
    s_tracks[aKey.form] = track;
    return track;
}
} // namespace

uint64_t GraphUpdate(uint32_t aForm)
{
    const auto it = s_tracks.find(aForm);
    const auto track = it == s_tracks.end() ? nullptr : it->second.lock();
    return track ? track->Update() : 0;
}

void PollStream()
{
    if (!Enabled())
        return;
    if (!Native::g_observeChannel.load())
        Native::g_observeChannel.store(&Observe);
    std::erase_if(s_tracks, [](const auto& aRow) { return aRow.second.expired(); });
}

void StopStream()
{
    Native::g_observeChannel.store(nullptr);
    s_tracks.clear();
    s_until.store(0);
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
        const auto it = s_tracks.find(at.value("form", 0u));
        const auto track = it == s_tracks.end() ? nullptr : it->second.lock();
        return track ? track->At(at.at("update").get<uint64_t>()) : Error("graph channel retired");
    }
    const bool take = aRequest.value("take", false);
    if (take)
        s_until.store((Clock::now() + std::chrono::seconds(3)).time_since_epoch().count());
    const auto played = LocalPlay::Played();
    auto actors = Json::array();
    for (const auto& [form, weak] : s_tracks)
        if (const auto track = weak.lock())
        {
            const bool playing = std::ranges::find(played, track->key, &GraphTime::actor) != played.end();
            auto row = track->Read(take, playing);
            if (!row.is_null())
                actors.push_back(std::move(row));
        }
    return {{"ok", true}, {"actors", std::move(actors)}};
}
} // namespace TestHarness::Graphs
