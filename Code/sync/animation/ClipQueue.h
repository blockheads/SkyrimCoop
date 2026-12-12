#pragma once
#include <animation/AnimationPort.h>
#include <map>
#include <memory>

namespace Coop
{
enum class ClipResult : uint8_t
{
    Pending,
    Bound,
    Failed,
    Superseded
};
struct ClipTicket
{
    ClipResult result{};
};

class ClipQueue
{
  public:
    [[nodiscard]] std::shared_ptr<ClipTicket> Request(const ActorKey& aKey, const ClipSet& aClip);
    void BetweenFrames(AnimationPort& aPort);
    void Shutdown(AnimationPort& aPort);

  private:
    struct Requester
    {
        ActorKey key;
        ClipSet clip;
        std::weak_ptr<ClipTicket> ticket;
    };
    struct Slot
    {
        uint64_t token{};
        Requester current;
        Requester next;
        [[nodiscard]] bool Finish(AnimationPort& aPort);
    };
    std::map<std::pair<uint32_t, uint8_t>, Slot> m_slots;
};
} // namespace Coop
