#pragma once
#include <Values/Identity.h>

namespace Coop
{
// Form numbers and graph addresses can both be reused. Generations are local to one load.
struct ActorKey
{
    WorldId world{};
    ActorLife body{};
    uint32_t form{};
    uint64_t registration{};
    uint64_t model{};
    uint64_t graph{};
    bool operator==(const ActorKey&) const = default;

    // A graph can be replaced without rebuilding the controller and model it poses.
    [[nodiscard]] bool SameModel(ActorKey aOther) const
    {
        aOther.graph = graph;
        return *this == aOther;
    }
};

// The player has no reference handle here. NPC handles are local to the host's current save.
struct ActorSource
{
    ActorLife body;
    uint32_t form{};
    uint32_t handle{};
    // A world actor can receive its graph and motion from another player without becoming a copy.
    PlayerId playback{};
    bool fighting{}; // Local census hint. Never changes authority or graph ownership.
    bool operator==(const ActorSource&) const = default;
};

struct GraphTime
{
    ActorKey actor;
    uint64_t tick{};
    uint64_t due{}; // The last update playback has reached, played or not.
    bool level{}; // Everything due fits in its next graph job.
};

class PlaybackActor
{
  public:
    ~PlaybackActor() = default;
    PlaybackActor(PlaybackActor&&) = delete;
    PlaybackActor& operator=(PlaybackActor&&) = delete;
    PlaybackActor(const PlaybackActor&) = delete;
    PlaybackActor& operator=(const PlaybackActor&) = delete;
    [[nodiscard]] const ActorKey& Key() const
    {
        return m_key;
    }

  private:
    friend class Copies;
    friend class Animation;
    explicit PlaybackActor(ActorKey aKey) : m_key(aKey)
    {
    }
    ActorKey m_key;
};
} // namespace Coop
