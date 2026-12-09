#pragma once

// The actors' action performer (CommonLibSSE-NG ActorMediator): PerformAction 38949, PerformComplexAction 38953.
struct ActorMediator
{
    virtual ~ActorMediator() = default;

    static ActorMediator* Get() noexcept;
};
