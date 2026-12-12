#pragma once
#include <scripts/ScriptPort.h>
#include <vector>

namespace Coop::Tests
{
struct FakeScripts final : ScriptPort
{
    struct Change
    {
        PlayerId player;
        ItemId item;
        int32_t count;
        bool operator==(const Change&) const = default;
    };
    std::vector<Change> heard;
    std::vector<ScriptMenu> menus;
    std::vector<ActorKey> targets;
    uint32_t Handle(const ActorKey& aCopy) override
    {
        return aCopy.form;
    }
    void Hear(const ScriptCause& aCause, ItemId aItem, int32_t aChange) override
    {
        heard.push_back({aCause.line.player, aItem, aChange});
    }
    bool ready{true};
    bool Show(const ScriptMenu& aMenu, const ActorKey& aTarget) override
    {
        if (!ready)
            return false;
        menus.push_back(aMenu);
        targets.push_back(aTarget);
        return true;
    }
};
} // namespace Coop::Tests
