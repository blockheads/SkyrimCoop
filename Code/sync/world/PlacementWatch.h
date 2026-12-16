#pragma once
#include <algorithm>
#include <cstddef>
#include <map>
#include <world/WorldPort.h>

namespace Coop
{
// Each placement pays for two lifetime checks, including blasts whose children need no entry.
// Check at most four per frame after a burst. Keep the cursor by value across removal and form reuse.
class PlacementWatch
{
  public:
    void Placed() { m_due += 2; }
    void Remember(ObjectAddress aRef) { m_handles[aRef.form] = aRef.handle; }
    void Forget(uint32_t aForm) { m_handles.erase(aForm); }

    [[nodiscard]] bool Matches(ObjectAddress aRef) const
    {
        const auto it = m_handles.find(aRef.form);
        return it != m_handles.end() && it->second == aRef.handle;
    }

    void CheckOne(const WorldPort& aPort, uint32_t aForm)
    {
        const auto it = m_handles.find(aForm);
        if (it != m_handles.end() && !aPort.Alive({aForm, it->second}))
            m_handles.erase(it);
    }

    void Check(const WorldPort& aPort, auto aLost)
    {
        m_due = std::min(m_due, m_handles.size());
        const auto count = std::min<size_t>(m_due, 4);
        m_due -= count;
        for (size_t i = 0; i < count; ++i)
        {
            auto it = m_handles.upper_bound(m_after);
            if (it == m_handles.end())
                it = m_handles.begin();
            const ObjectAddress ref{it->first, it->second};
            m_after = ref.form;
            if (!aPort.Alive(ref))
            {
                m_handles.erase(it);
                aLost(ref);
            }
        }
    }

  private:
    std::map<uint32_t, uint32_t> m_handles;
    size_t m_due{};
    uint32_t m_after{};
};
} // namespace Coop
