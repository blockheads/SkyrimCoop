#pragma once

#include <animation/ReplayState.h>

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <vector>

// The host's answers to action holds as this game heard them (HoldService writes), by the acting actor's session id and the
// action's tick: what a copy's replayed kill move goes by (AnimationSystem). Entries live until the copy's replay
// passes that tick, the actor leaves, or the session ends.
struct ActionHolds
{
    struct Answer
    {
        uint64_t Tick{};
        uint32_t HoldId{}; // 0: refused
        bool Held{};       // false: refused or ended
    };

    // Kept by action tick: a copy's replay behind its owner still finds an earlier answer.
    void Set(uint32_t aActorId, Answer aAnswer) noexcept
    {
        auto& answers = m_answers[aActorId];
        std::erase_if(answers, [&](const Answer& acKept) { return acKept.Tick == aAnswer.Tick; });
        answers.push_back(aAnswer);
    }
    // The hold ended (its members given back): a replay of its action arriving later is not played.
    void End(uint32_t aHoldId) noexcept
    {
        if (!aHoldId)
            return;
        for (auto& [cActorId, answers] : m_answers)
            for (Answer& answer : answers)
                if (answer.HoldId == aHoldId)
                    answer.Held = false;
    }
    // The copy's replay has passed aTick (actions replay in tick order): older answers are no longer needed.
    void Passed(uint32_t aActorId, uint64_t aTick) noexcept
    {
        const auto cAnswers = m_answers.find(aActorId);
        if (cAnswers == m_answers.end())
            return;
        std::erase_if(cAnswers->second, [&](const Answer& acKept) { return acKept.Tick <= aTick; });
        if (cAnswers->second.empty())
            m_answers.erase(cAnswers);
    }
    void Forget(uint32_t aActorId) noexcept { m_answers.erase(aActorId); }
    void Clear() noexcept { m_answers.clear(); }

    // The hold of the action aActorId took at aTick.
    [[nodiscard]] ReplayState::HoldAnswer Of(uint32_t aActorId, uint64_t aTick) const noexcept
    {
        const auto cAnswers = m_answers.find(aActorId);
        if (cAnswers == m_answers.end())
            return ReplayState::HoldAnswer::kUnknown;
        const auto cAnswer = std::ranges::find(cAnswers->second, aTick, &Answer::Tick);
        if (cAnswer == cAnswers->second.end())
            return ReplayState::HoldAnswer::kUnknown;
        return cAnswer->Held ? ReplayState::HoldAnswer::kHeld : ReplayState::HoldAnswer::kRefused;
    }

private:
    std::unordered_map<uint32_t, std::vector<Answer>> m_answers;
};
