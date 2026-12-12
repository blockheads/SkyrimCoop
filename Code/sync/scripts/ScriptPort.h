#pragma once
#include <Values/ScriptActions.h>
#include <core/ActorTypes.h>

namespace Coop
{
struct ScriptPort
{
    virtual ~ScriptPort() = default;
    // The frame thread supplies a stable reference for a published registration.
    [[nodiscard]] virtual uint32_t Handle(const ActorKey& aCopy) = 0;
    virtual void Show(const ScriptMenu& aMenu, const ActorKey& aTarget) = 0;
};
} // namespace Coop
