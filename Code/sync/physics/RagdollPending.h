#pragma once

#include <physics/BodyPrediction.h>
#include <Structs/BodyFrame.h>
#include <map>
#include <vector>

// Frames wait for the copy's next native physics update, before it maps bodies onto bones.
class RagdollPending
{
  public:
    // A copy's driver runs every Havok step (63562 from prePhysics, two in most frames) and its frames come once a frame:
    // the later steps of that frame steer to them again. Not in a later frame: one with none (this game's player took
    // the body) repeats nothing. Called once a frame, before that frame's frames are put.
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

    // For one Havok step at aNowMs: its fresh frames, else this frame's again (never a place), moved on by their
    // velocities (knockdown-front-and-back, 2026-12-06: steered every other step, its own controllers pulled it back in
    // the others and its bodies shook). A rest's too: its placer sees each step (its powered joints).
    std::vector<Drive> TakeStep(uint32_t aCopy, uint64_t aNowMs)
    {
        auto fresh = Take(aCopy);
        if (!fresh.empty())
        {
            if (m_last.size() >= 512 && !m_last.contains(aCopy))
                m_last.clear();
            Last& last = m_last[aCopy] = {.At = aNowMs, .Frame = m_frame};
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
        const float cSeconds = static_cast<float>(aNowMs - it->second.At) / 1000.f;
        std::vector<Drive> again;
        for (const Drive& cDrive : it->second.Drives)
            again.push_back({.Frame = cDrive.Rest ? cDrive.Frame : BodyPrediction::Predict(cDrive.Frame, cSeconds), .Rest = cDrive.Rest});
        return again;
    }

  private:
    struct Last
    {
        uint64_t At{};
        uint64_t Frame{};
        std::vector<Drive> Drives;
    };
    std::map<uint32_t, std::map<uint8_t, Drive>> m_copies;
    std::map<uint32_t, Last> m_last;
    uint64_t m_frame{};
};
