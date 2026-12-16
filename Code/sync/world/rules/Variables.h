#pragma once
#include <Values/WorldObject.h>
#include <optional>
#include <party/ActivityTypes.h>
#include <span>
#include <world/VariableTypes.h>

namespace Coop
{
[[nodiscard]] std::optional<float> BeastTotal(const GlobalReading& aPool, float aDelta);
[[nodiscard]] std::optional<uint16_t> GlobalTarget(std::span<const uint8_t> aCode, uint32_t aOpcode, uint32_t aOffset,
                                                    bool aSkip, bool aScan);

struct GlobalEffect
{
    bool observe{}, personal{};
    std::optional<GlobalWrite> write;
};
enum class GlobalAction : uint8_t
{
    Personal,
    Points,
    Refresh,
    Ignore
};
struct PointEdit
{
    bool refresh{};
    std::optional<float> total;
};

[[nodiscard]] bool PersonalGlobal(uint32_t aForm, bool aTable, std::span<const uint32_t> aDefaults, bool aKnown);
[[nodiscard]] bool RestorableCounters(std::span<const uint32_t> aDefaults, const std::map<uint32_t, float>& aSaved);
[[nodiscard]] CounterRestore RestoreCounter(const GlobalReading& aRead, float aValue);
[[nodiscard]] GlobalEffect ObserveGlobal(uint32_t aForm, bool aPlaying, bool aScriptPersonal, bool aSoloWriter,
                                         bool aPointPool, float aBefore, float aValue);
[[nodiscard]] GlobalAction RouteGlobal(const GlobalWrite& aWrite, bool aHost, bool aKnown);
[[nodiscard]] bool AcceptBeastPoints(PlayerId aSender, const ActorFacts& aActor, const BeastPointChange& aChange);
[[nodiscard]] PointEdit ApplyBeastPoints(const std::optional<GlobalReading>& aPool, float aDelta);
[[nodiscard]] bool ReadSharedGlobal(uint32_t aForm, bool aPersonal, bool aHost);
[[nodiscard]] bool SeedGlobal(const GlobalReading& aValue, bool aPersonal);
[[nodiscard]] bool ReconcileGlobal(const std::optional<GlobalReading>& aValue, const float* apRecorded, bool aHost);
[[nodiscard]] bool SendWorldChange(PlayerId aHere, PlayerId aPlayer, bool aJoining);
} // namespace Coop
