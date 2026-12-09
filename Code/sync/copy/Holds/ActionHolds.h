#pragma once

#include <animation/ReplayState.h>

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <vector>

// The host's answers to action holds as this game heard them (HoldService writes), by the acting actor's session id and the
// action's tick: what a copy's replayed kill move and forwarded-hit drop go by (AnimationSystem, ActorValueService).
struct ActionHolds
{
    struct Answer
    {
        uint64_t Tick{};
        uint32_t HoldId{};              // 0: refused
        std::vector<uint32_t> Members; // session ids
        bool Held{};                  // false: refused or ended
        uint8_t Kind{};
    };

    // Kept by action tick: a copy's replay behind its owner still finds an earlier answer.
    void Set(uint32_t aActorId, Answer aAnswer) noexcept
    {
        auto& answers = m_answers[aActorId];
        std::erase_if(answers, [&](const Answer& acKept) { return acKept.Tick == aAnswer.Tick; });
        if (answers.size() == cKept)
            answers.erase(answers.begin());
        answers.push_back(std::move(aAnswer));
    }
    // The hold ended (its members given back): a replay of its action arriving later is not played.
    void End(uint32_t aHoldId) noexcept
    {
        for (auto& [cActorId, answers] : m_answers)
            for (Answer& answer : answers)
                if (aHoldId && answer.HoldId == aHoldId)
                    answer.Held = false;
    }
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

    // The id of the live hold of aKind aActorId acts in on aMemberId, 0 if none (a kill move: a forwarded hit between
    // them is its blow).
    [[nodiscard]] uint32_t Live(uint32_t aActorId, uint32_t aMemberId, uint8_t aKind) const noexcept
    {
        const auto cAnswers = m_answers.find(aActorId);
        if (cAnswers == m_answers.end())
            return 0;
        const auto cLive = std::ranges::find_if(cAnswers->second, [&](const Answer& acAnswer) {
            return acAnswer.Held && acAnswer.Kind == aKind && std::ranges::find(acAnswer.Members, aMemberId) != acAnswer.Members.end();
        });
        return cLive == cAnswers->second.end() ? 0 : cLive->HoldId;
    }

private:
    static constexpr size_t cKept = 8; // answers per actor, the oldest dropped
    std::unordered_map<uint32_t, std::vector<Answer>> m_answers;
};
