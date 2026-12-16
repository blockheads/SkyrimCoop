#pragma once
#include <scripts/ScriptTypes.h>

namespace Coop
{
enum class NativeEntry : uint8_t
{
    Original,
    Zero,
    Dispatch
};
enum class NativePath : uint8_t
{
    Run,
    Gift,
    Stat,
    Suppress
};
enum class StageCaller : uint8_t
{
    Ignore,
    Immediate,
    Parent
};
enum class ArmorProbe : uint8_t
{
    Ignore,
    Inspect,
    Dress
};

struct NativeRoute
{
    NativePath path{};
    bool disable{}, place{}, moveCopy{}, dress{};
    [[nodiscard]] static NativeEntry Enter(NativeTask aTask, bool aReady);
    [[nodiscard]] static NativeRoute Decide(const ScriptView& aView, const NativeKind& aKind, const NativePlan& aPlan,
                                            uint32_t aSelf, bool aMessage, bool aPlacement, bool aMove);
    [[nodiscard]] static ArmorProbe Equip(bool aEquipItem, bool aCaller, std::optional<bool> aArmor = {});
    [[nodiscard]] static StageCaller Source(const NativeCall& aCall, const NativePlan& aPlan, const ScriptCause& aCause,
                                            bool aActive, std::optional<uint32_t> aCaller);
};

struct NativeEffects
{
    bool grant{}, changed{}, achievement{}, progress{}, subgraph{}, timer{}, alias{};
};

struct NativeResult
{
    bool completed{}, pending{};
    [[nodiscard]] bool Accepted() const;
    [[nodiscard]] NativeEffects Effects(const NativePlan& aPlan, const NativeKind& aKind, bool aGrant,
                                        uint32_t aGraphTarget, uint32_t aAchievement) const;
};
} // namespace Coop
