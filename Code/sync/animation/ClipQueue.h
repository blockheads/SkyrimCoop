#pragma once
#include <animation/AnimationPort.h>
#include <atomic>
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
    struct Reader final : ClipCallback
    {
        Requester request;
        ClipLock lock;
        uint64_t set{};
        std::atomic<bool> called;
        void Loaded(uint64_t aSet) override;
        void Start(AnimationPort& aPort);
        [[nodiscard]] bool Finish(AnimationPort& aPort);
        void Retire(AnimationPort& aPort);
    };

    struct Slot
    {
        std::unique_ptr<Reader> reader;
        Requester next;
    };
    std::map<std::pair<uint32_t, uint8_t>, Slot> m_slots;
};
} // namespace Coop
