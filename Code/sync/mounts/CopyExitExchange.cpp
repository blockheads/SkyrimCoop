#include <algorithm>
#include <mounts/CopyExitExchange.h>
#include <mounts/rules/CopyExit.h>

namespace Coop
{
namespace
{
// One waiting exit for each riding copy. Older ones belong to copies that left without replay.
constexpr size_t kMostWaiting = 64;
} // namespace

void CopyExits::Await(const ActorKey& aKey, uint32_t aCell)
{
    const std::scoped_lock lock(m_lock);
    std::erase_if(m_waiting, [&aKey](const Waiting& aEntry) {
        return aEntry.key.world == aKey.world && aEntry.key.body.actor == aKey.body.actor;
    });
    if (m_waiting.size() >= kMostWaiting)
        m_waiting.erase(m_waiting.begin());
    m_waiting.push_back({aKey, aCell, {}});
}

bool CopyExits::Write(const ActorKey& aKey, uint8_t aShown, uint8_t aReplayed, bool aNear, uint32_t aCell)
{
    const std::scoped_lock lock(m_lock);
    const auto entry = std::ranges::find(m_waiting, aKey, &Waiting::key);
    if (entry == m_waiting.end())
        return true;
    switch (DecideSitWrite(entry->cell, aShown, aReplayed, aNear, aCell))
    {
    case SitWrite::Write:
        return true;
    case SitWrite::Release:
        m_waiting.erase(entry);
        return true;
    case SitWrite::Defer:
        entry->posted = CopyExit{aKey, entry->cell, aShown};
        return false;
    }
    return true;
}

std::vector<CopyExit> CopyExits::Take()
{
    const std::scoped_lock lock(m_lock);
    std::vector<CopyExit> result;
    std::erase_if(m_waiting, [&result](const Waiting& aEntry) {
        if (!aEntry.posted)
            return false;
        result.push_back(*aEntry.posted);
        return true;
    });
    return result;
}
} // namespace Coop
