#pragma once
#include <functional>
#include <map>
#include <scripts/ScriptPort.h>
#include <set>
#include <string>
#include <utility>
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
    using Installed = std::map<uint32_t, ScriptQuest>;
    Installed installed;
    FakeScripts() = default;
    explicit FakeScripts(Installed aRecords) : installed(std::move(aRecords)) {}
    std::vector<BodyMethod> actions;
    bool acceptMethod{true};
    std::function<void(const BodyMethod&)> onInvoke;
    std::vector<BodyDrop> warnings;
    void WarnScript(BodyDrop aReason) override
    {
        warnings.push_back(aReason);
    }
    std::vector<uint32_t> PersonalQuests(bool (*aMatch)(ScriptQuest)) const override
    {
        std::vector<uint32_t> quests;
        for (const auto& [form, quest] : installed)
            if (aMatch(quest))
                quests.push_back(form);
        return quests;
    }
    bool Invoke(const BodyMethod& aMethod) override
    {
        if (!acceptMethod)
            return false;
        if (onInvoke)
            onInvoke(aMethod);
        actions.push_back(aMethod);
        return true;
    }
    std::set<std::pair<uint32_t, uint32_t>> links, stages;
    std::vector<StageRequest> advanced;
    void Stage(const ScriptCause&, const StageRequest& aStage) override
    {
        if (links.contains({aStage.source, aStage.quest}) && stages.contains({aStage.quest, aStage.stage}))
            advanced.push_back(aStage);
    }
    std::function<CreatedReference(const ActorKey&, const ScriptPlacement&)> onPlace;
    std::vector<std::pair<ActorKey, ScriptPlacement>> placements;
    std::vector<std::pair<WaitingStack, LocalPlacement>> placed;
    CreatedReference PlaceAtPlayer(const ActorKey& aPlayer, const ScriptPlacement& aWhat) override
    {
        placements.emplace_back(aPlayer, aWhat);
        return onPlace ? onPlace(aPlayer, aWhat) : CreatedReference{};
    }
    bool resumePlacement{true};
    std::vector<CreatedReference> discarded;
    std::function<void(const CreatedReference&)> onDiscard;
    void DiscardPlacement(const CreatedReference& aCreated) override
    {
        discarded.push_back(aCreated);
        if (onDiscard)
            onDiscard(aCreated);
    }
    bool ReturnPlacement(WaitingStack aStack, const LocalPlacement& aReference) override
    {
        if (!resumePlacement)
            return false;
        placed.emplace_back(aStack, aReference);
        return aReference.actor || aReference.object.handle;
    }
    std::vector<PlayerStat> statCalls;
    std::vector<std::pair<WaitingStack, std::optional<int32_t>>> numberReturns;
    std::map<std::string, int32_t> stats;
    std::string miscStats;
    std::shared_ptr<StatCompletion> delayed;
    bool delayStat{}, refuseStat{};
    bool RunStat(const PlayerStat& aCall, std::shared_ptr<StatCompletion> aResult) override
    {
        statCalls.push_back(aCall);
        if (refuseStat)
            return false;
        if (aCall.kind == StatKind::Increment)
            stats[aCall.name] += aCall.amount;
        if (aCall.kind == StatKind::Query)
            aResult->value = stats[aCall.name];
        if (delayStat)
            delayed = std::move(aResult);
        else
            aResult->done = true;
        return true;
    }
    std::string ReadStats() override { return miscStats; }
    void ReturnNumber(WaitingStack aStack, std::optional<int32_t> aValue) override
    {
        numberReturns.emplace_back(aStack, aValue);
    }
    std::optional<bool> visible{false};
    std::vector<SightTarget> checks;
    std::vector<std::pair<WaitingStack, bool>> returns;
    std::optional<bool> See(SightTarget aTarget, const std::optional<ActorKey>&) override
    {
        checks.push_back(aTarget);
        return visible;
    }
    void Resume(WaitingStack aStack, bool aSees) override
    {
        returns.emplace_back(aStack, aSees);
    }
    std::optional<ItemId> watched; // The reference alias registered this inventory event filter.
    std::vector<Change> heard;
    std::vector<ScriptMenu> menus;
    std::vector<ActorKey> targets;
    uint32_t Handle(const ActorKey& aCopy) override
    {
        return aCopy.form;
    }
    void Hear(const ScriptCause& aCause, ItemId aItem, int32_t aChange) override
    {
        if (!watched || *watched == aItem)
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
