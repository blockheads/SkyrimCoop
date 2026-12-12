#pragma once

#include <cstdint>
#include <limits>
#include <map>

namespace TestHarness
{
// Main::Update (36564) still calls us when the world is frozen. A pausing menu also skips the world.
class FrameStepper
{
public:
    void Freeze(bool aFrozen)
    {
        m_frozen = aFrozen;
        m_steps = 0;
    }

    [[nodiscard]] bool Step(uint32_t aFrames)
    {
        if (!m_frozen || !aFrames || aFrames > std::numeric_limits<uint32_t>::max() - m_steps)
            return false;
        m_steps += aFrames;
        return true;
    }

    [[nodiscard]] bool Poll(bool aRan)
    {
        if (aRan)
        {
            ++m_worldFrames;
            if (m_steps)
                --m_steps;
        }
        return m_frozen && !m_steps;
    }

    [[nodiscard]] bool Frozen() const { return m_frozen; }
    [[nodiscard]] uint32_t StepsLeft() const { return m_steps; }
    [[nodiscard]] uint64_t WorldFrames() const { return m_worldFrames; }

private:
    bool m_frozen{};
    uint32_t m_steps{};
    uint64_t m_worldFrames{};
};

// Key by the reference handle, including its generation. Keep the original settings on repeated freezes.
// Without kProcessMe a dying actor never finishes its graph update (41466).
template <class Before> class FrozenActors
{
public:
    enum class Life
    {
        Alive,
        Dead,
        Gone
    };

    Before& Remember(uint32_t aHandle, Before aBefore)
    {
        return m_saved.try_emplace(aHandle, aBefore).first->second;
    }

    template <class Restore> bool Thaw(uint32_t aHandle, const Restore& aRestore)
    {
        auto saved = m_saved.extract(aHandle);
        if (saved.empty())
            return false;
        aRestore(aHandle, saved.mapped());
        return true;
    }

    template <class Read, class Restore> void Poll(const Read& aRead, const Restore& aRestore)
    {
        for (auto it = m_saved.begin(); it != m_saved.end();)
        {
            const auto life = aRead(it->first, it->second);
            if (life == Life::Alive)
            {
                ++it;
                continue;
            }
            auto saved = m_saved.extract(it++);
            if (life == Life::Dead)
                aRestore(saved.key(), saved.mapped());
        }
    }

    template <class Restore> void Stop(const Restore& aRestore)
    {
        while (!m_saved.empty())
            Thaw(m_saved.begin()->first, aRestore);
    }

private:
    std::map<uint32_t, Before> m_saved;
};
} // namespace TestHarness
