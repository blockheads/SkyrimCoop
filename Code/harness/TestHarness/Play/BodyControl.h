#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <optional>
#include <utility>

namespace TestHarness::Bodies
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
    enum class Life : uint8_t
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
        const auto saved = m_saved.extract(aHandle);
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
            const auto saved = m_saved.extract(it++);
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

// Jitter ignores subpixel reversals and teleports. Travel still needs the raw step to catch a copy
// crossing the screen in several consecutive jumps.
struct JitterPath
{
    using Point = std::array<float, 3>;
    Point first{}, last{}, step{};
    float path{}, biggest{};
    // How far each reversal stepped back along the step before (the smaller step's length at most).
    float backtrack{}, lastBack{};
    uint32_t reversals{};
    bool started{};

    float Add(Point aPoint)
    {
        if (!started)
        {
            first = last = aPoint;
            started = true;
            return 0;
        }
        Point delta{};
        float dot = 0;
        for (std::size_t i = 0; i < 3; ++i)
        {
            delta[i] = aPoint[i] - last[i];
            dot += delta[i] * step[i];
        }
        last = aPoint;
        lastBack = 0;
        const float length = std::hypot(delta[0], delta[1], delta[2]);
        if (length > 200.f)
        {
            step = {};
            return length;
        }
        const float before = std::hypot(step[0], step[1], step[2]);
        if (length > 0.02f && dot < 0 && before > 0.02f)
        {
            ++reversals;
            lastBack = -dot / std::max(before, length);
            backtrack += lastBack;
        }
        path += length;
        biggest = std::max(biggest, length);
        step = delta;
        return length;
    }

    [[nodiscard]] float Net() const
    {
        return std::hypot(last[0] - first[0], last[1] - first[1], last[2] - first[2]);
    }
};

// Count turns in any 60 frames, and how far they stepped back, including a burst that straddles getting up.
struct ReversalWindow
{
    std::deque<std::pair<uint32_t, float>> turns;
    uint32_t most{};
    float units{}, mostUnits{};

    void Add(uint32_t aFrame, float aBack = 0.f)
    {
        while (!turns.empty() && aFrame - turns.front().first >= 60)
        {
            units -= turns.front().second;
            turns.pop_front();
        }
        turns.emplace_back(aFrame, aBack);
        units += aBack;
        most = std::max(most, static_cast<uint32_t>(turns.size()));
        mostUnits = std::max(mostUnits, units);
    }
};

struct StandingTravel
{
    uint32_t lastFrame{}, racing{}, warps{}, sweep{}, cell{}, changes{}, cellFrames{}, hidden{};
    std::optional<JitterPath::Point> drawn;
    uintptr_t shownModel{};

    void Observe(uint32_t aFrame, uint32_t aCell, float aStep, bool aStanding)
    {
        if (lastFrame + 1 != aFrame)
            racing = 0;
        lastFrame = aFrame;
        racing = aStanding && aStep > 32.f ? racing + 1 : 0;
        if (racing == 1)
            ++warps;
        sweep = std::max(sweep, racing);
        Enter(aCell);
    }

    // What a player sees. A model hidden before its first draw (the copy's first-frame wait) neither races nor ends a
    // sweep, and the next drawn frame steps from the last drawn place. A model once drawn is measured hidden or not.
    float See(uint32_t aFrame, uint32_t aCell, const JitterPath::Point& aAt, bool aStanding, bool aHidden,
              uintptr_t aModel)
    {
        if (!aHidden)
            shownModel = aModel;
        else if (aModel != shownModel)
        {
            ++hidden;
            if (lastFrame + 1 == aFrame)
                lastFrame = aFrame;
            Enter(aCell);
            return 0.f;
        }
        const float step = drawn ? std::hypot(aAt[0] - (*drawn)[0], aAt[1] - (*drawn)[1], aAt[2] - (*drawn)[2]) : 0.f;
        drawn = aAt;
        Observe(aFrame, aCell, step, aStanding);
        return step;
    }

  private:
    void Enter(uint32_t aCell)
    {
        if (!aCell)
            return;
        if (cell && cell != aCell)
        {
            ++changes;
            cellFrames = 0;
        }
        cell = aCell;
        ++cellFrames;
    }
};
} // namespace TestHarness::Bodies
