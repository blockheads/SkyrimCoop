#pragma once

#include <atomic>
#include <join/rules/SaveRequests.h>
#include <memory>
#include <string>
#include <utility>

namespace Coop
{
// One publication shared by native requests and menu readers. Only the serial owner starts a boundary.
class SavePublication
{
  public:
    using View = std::shared_ptr<const SaveAccess>;

    [[nodiscard]] View Read() const noexcept
    {
        return m_current.load();
    }

    // Begin before changing the world or taking the next host snapshot. Failed captures leave writes closed.
    View Begin(SaveMode aMode, uint64_t aWorld)
    {
        auto next = std::make_shared<const SaveAccess>(SaveAccess{aMode, aWorld});
        const auto previous = m_current.exchange(next);
        if (previous->mode != aMode || (aMode != SaveMode::Guest && previous->world != aWorld))
            m_toldAutosave = false;
        return next;
    }

    // The old archive remains recoverable until Skyrim supplies evidence of the new world.
    // A host without a world can neither write nor publish. Guest and solo load rules stay in force.
    void PreparingLoad()
    {
        if (Read()->mode == SaveMode::Host)
            Begin(SaveMode::Host, 0);
    }

    // Serial drain only. Guest installation and host loads change worlds within the same visit.
    [[nodiscard]] SaveRefusal Refusal(SaveRequest aRequest, SaveFailure aReason, std::string_view aChooser = {})
    {
        auto answer = ExplainRefusal(aRequest, aReason, m_toldAutosave, aChooser);
        if (!answer.notice.empty() && IsAutosave(aRequest))
            m_toldAutosave = true;
        return answer;
    }

    [[nodiscard]] View Publish(View aBoundary, std::shared_ptr<const std::string> aRecords,
                               GuestSamples aSamples = {})
    {
        if (!aBoundary || aBoundary->mode != SaveMode::Host || !aBoundary->world || aBoundary->records ||
            !aRecords || aRecords->empty())
            return {};
        auto ready = std::make_shared<const SaveAccess>(
            SaveAccess{aBoundary->mode, aBoundary->world, std::move(aRecords), std::move(aSamples)});
        if (!m_current.compare_exchange_strong(aBoundary, ready))
            return {};
        return ready;
    }

  private:
    bool m_toldAutosave{};
    std::atomic<View> m_current{std::make_shared<const SaveAccess>()};
};
} // namespace Coop
