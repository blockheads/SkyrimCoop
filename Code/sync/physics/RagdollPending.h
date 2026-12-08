#pragma once

#include <Structs/BodyFrame.h>
#include <map>
#include <vector>

// Frames wait for the copy's next native physics update, before it maps bodies onto bones.
class RagdollPending
{
  public:
    struct Drive
    {
        BodyFrame Frame;
        bool Place{};
        bool Rest{}; // its owner's rest: glided, put there once, put to sleep, then left (RestPlacer)
    };

    void Put(uint32_t aCopy, const BodyFrame& acFrame, bool aPlace, bool aRest = false)
    {
        if (m_copies.size() >= 512 && !m_copies.contains(aCopy))
            m_copies.clear();
        auto& drive = m_copies[aCopy][acFrame.Key.Index];
        drive.Frame = acFrame;
        drive.Place |= aPlace;
        drive.Rest |= aRest;
    }

    [[nodiscard]] bool Has(uint32_t aActor) const noexcept { return m_copies.contains(aActor); }

    std::vector<Drive> Take(uint32_t aCopy)
    {
        std::vector<Drive> out;
        if (const auto it = m_copies.find(aCopy); it != m_copies.end())
        {
            for (const auto& [cIndex, cDrive] : it->second)
                out.push_back(cDrive);
            m_copies.erase(it);
        }
        return out;
    }

  private:
    std::map<uint32_t, std::map<uint8_t, Drive>> m_copies;
};
