#pragma once
#include <Values/ActorMotion.h>
#include <core/ActorTypes.h>
#include <scenes/SceneTypes.h>

namespace Coop
{
struct ScenePort
{
    virtual ~ScenePort() = default;
    [[nodiscard]] virtual ScreenView Read() const = 0;
    // Read on a live world's frame thread, with TES and the image clock available.
    [[nodiscard]] virtual ScreenImages Images() const = 0;
    [[nodiscard]] virtual ScenePlayer Stage(const Location& aHost) const = 0;
    [[nodiscard]] virtual std::optional<PackageSlot> StartPackage(uint32_t aForm) = 0;
    virtual void EndPackage(PackageSlot aSlot) = 0;
    // A false result made no change. A target, when supplied, is the current local registration.
    virtual bool Play(const ScreenEffect& aEffect, const SceneTarget* apTarget) = 0;
    virtual bool Open(const ScreenQuestion& aBox) = 0;
    [[nodiscard]] virtual std::optional<ScreenAnswer> Poll() = 0;
    virtual void Close(ActionId aId) = 0;
    virtual void Resume(WaitingStack aStack, int32_t aAnswer) = 0;
};
} // namespace Coop
