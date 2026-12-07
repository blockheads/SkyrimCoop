#pragma once

#include <physics/BodyPrediction.h>
#include <Structs/BodyFrame.h>
#include <map>
#include <vector>

// Frames wait for the copy's next native physics update, before it maps bodies onto bones.
class RagdollPending
{
  public:
    // Once a frame, before that frame's frames: a copy's later Havok steps repeat only its own (physics.md, "A copy is
    // driven in every Havok step").
    void NextFrame() noexcept { ++m_frame; }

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
    // Frames for its next step: queued, or this frame's to repeat (TakeStep).
    [[nodiscard]] bool HasStep(uint32_t aActor) const noexcept
    {
        const auto it = m_last.find(aActor);
        return Has(aActor) || (it != m_last.end() && it->second.Frame == m_frame);
    }

    std::vector<Drive> Take(uint32_t aCopy)
    {
        std::vector<Drive> out;
        if (auto it = m_copies.find(aCopy); it != m_copies.end())
        {
            for (auto& [index, drive] : it->second)
                out.push_back(std::move(drive));
            m_copies.erase(it);
        }
        return out;
    }

    // One Havok step of aStepSeconds (58291's delta): its fresh frames, else this frame's again moved on by the steps
    // since, never a place.
    std::vector<Drive> TakeStep(uint32_t aCopy, float aStepSeconds)
    {
        auto fresh = Take(aCopy);
        if (!fresh.empty())
        {
            if (m_last.size() >= 512 && !m_last.contains(aCopy))
                m_last.clear();
            Last& last = m_last[aCopy] = {.Frame = m_frame};
            for (const Drive& cDrive : fresh)
                last.Drives.push_back({.Frame = cDrive.Frame, .Rest = cDrive.Rest});
            return fresh;
        }
        const auto it = m_last.find(aCopy);
        if (it == m_last.end() || it->second.Frame != m_frame)
        {
            if (it != m_last.end())
                m_last.erase(it);
            return {};
        }
        it->second.Seconds += aStepSeconds;
        std::vector<Drive> again;
        for (const Drive& cDrive : it->second.Drives)
            again.push_back({.Frame = cDrive.Rest ? cDrive.Frame : BodyPrediction::Predict(cDrive.Frame, it->second.Seconds), .Rest = cDrive.Rest});
        return again;
    }

  private:
    struct Last
    {
        float Seconds{}; // simulated since its frames were taken
        uint64_t Frame{};
        std::vector<Drive> Drives;
    };
    std::map<uint32_t, std::map<uint8_t, Drive>> m_copies;
    std::map<uint32_t, Last> m_last;
    uint64_t m_frame{};
};
