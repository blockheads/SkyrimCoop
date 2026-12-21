#pragma once
#include <mounts/CopyExitTypes.h>
#include <mutex>
#include <vector>

namespace Coop
{
// Copies waiting for their exit clip's end. Await and Take run on the main thread, Write on any graph job.
class CopyExits
{
  public:
    void Await(const ActorKey& aKey, uint32_t aCell);
    // True: write replay's sit. False: keep the shown sit; its exit is posted for the main thread.
    [[nodiscard]] bool Write(const ActorKey& aKey, uint8_t aShown, uint8_t aReplayed, bool aNear, uint32_t aCell);
    // Each posted exit once. Its copy no longer waits.
    [[nodiscard]] std::vector<CopyExit> Take();

  private:
    struct Waiting
    {
        ActorKey key;
        uint32_t cell{};
        std::optional<CopyExit> posted;
    };
    std::mutex m_lock;
    std::vector<Waiting> m_waiting;
};
} // namespace Coop
