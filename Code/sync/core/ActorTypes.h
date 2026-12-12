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
};

struct GraphTime
{
    ActorKey actor;
    uint64_t tick{};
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
    explicit PlaybackActor(ActorKey aKey) : m_key(aKey)
    {
    }
    ActorKey m_key;
};
} // namespace Coop
