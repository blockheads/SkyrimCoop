#pragma once
#include <core/GameLoop.h>
#include <head_tracking/TrackingPort.h>
#include <memory>

namespace Coop
{
class HeadTracking
{
  public:
    explicit HeadTracking(TrackingPort* apPort) : m_port(apPort)
    {
    }
    const Looks& Capture(GameLoop, std::span<const ActorSource> aSources, uint64_t aNow, bool aPlaying);
    void Present(GameLoop, const std::shared_ptr<const CopyView>& aActors);
    void Shutdown(GameLoop);

  private:
    TrackingPort* m_port;
    TrackingCallbacks m_input;
    std::map<SubjectId, ProjectedLook> m_projected;
    uint64_t m_next{};
    Looks m_observed, m_shown;
    std::shared_ptr<const CopyView> m_previous;
};
} // namespace Coop
