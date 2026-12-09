#pragma once

#include <time/IWaitBridge.h>

#include <NoCopyMove.h>

class WaitBridge final : public IWaitBridge
{
  public:
    WaitBridge() = default;
    ~WaitBridge() override;
    NO_COPY_MOVE(WaitBridge);

    void SetCallbacks(Callbacks aCallbacks) noexcept override;
    bool Prepare(uint32_t aHours, bool aSleeping, bool aDriver) noexcept override;
    [[nodiscard]] bool IsReady() const noexcept override;
    void Begin() noexcept override;
    void Step(uint32_t aRemainingSeconds) noexcept override;
    void End() noexcept override;
};
