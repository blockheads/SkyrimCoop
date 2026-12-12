#pragma once
#include <scripts/ScriptPort.h>
#include <vector>

namespace Coop::Tests
{
struct FakeScripts final : ScriptPort
{
    std::vector<ScriptMenu> menus;
    std::vector<ActorKey> targets;
    uint32_t Handle(const ActorKey& aCopy) override
    {
        return aCopy.form;
    }
    void Show(const ScriptMenu& aMenu, const ActorKey& aTarget) override
    {
        menus.push_back(aMenu);
        targets.push_back(aTarget);
    }
};
} // namespace Coop::Tests
