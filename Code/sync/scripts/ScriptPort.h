#pragma once
#include <Values/ScriptActions.h>
#include <Values/Sight.h>
#include <core/ActorTypes.h>
#include <scripts/ScriptTypes.h>

namespace Coop
{
struct ScriptPort
{
    virtual ~ScriptPort() = default;
    [[nodiscard]] virtual std::vector<uint32_t> PersonalQuests(bool (*aMatch)(ScriptQuest)) const = 0;
    virtual void WarnScript(BodyDrop aReason) = 0;
    [[nodiscard]] virtual bool Invoke(const BodyMethod& aMethod) = 0;
    virtual void Stage(const ScriptCause& aCause, const StageRequest& aStage) = 0;
    // The frame thread supplies a stable reference for a published registration.
    [[nodiscard]] virtual uint32_t Handle(const ActorKey& aCopy) = 0;
    virtual void Hear(const ScriptCause& aCause, ItemId aItem, int32_t aChange) = 0;
    // False only before any native open was issued, while the actor lacks a usable process.
    [[nodiscard]] virtual bool Show(const ScriptMenu& aMenu, const ActorKey& aTarget) = 0;
    // An unavailable camera gives no observation. An unloaded target is out of sight.
    [[nodiscard]] virtual std::optional<bool> See(SightTarget aTarget, const std::optional<ActorKey>& aCopy) = 0;
    virtual void Resume(WaitingStack aStack, bool aSees) = 0;
    [[nodiscard]] virtual bool RunStat(const PlayerStat& aCall, std::shared_ptr<StatCompletion> aResult) = 0;
    [[nodiscard]] virtual std::string ReadStats() = 0;
    virtual void ReturnNumber(WaitingStack aStack, std::optional<int32_t> aValue) = 0;
    [[nodiscard]] virtual CreatedReference PlaceAtPlayer(const ActorKey& aPlayer, const ScriptPlacement& aWhat) = 0;
    virtual void DiscardPlacement(const CreatedReference& aCreated) = 0;
    // True only for a live reference returned to the original waiting stack.
    virtual bool ReturnPlacement(WaitingStack aStack, const LocalPlacement& aReference) = 0;
};
} // namespace Coop
