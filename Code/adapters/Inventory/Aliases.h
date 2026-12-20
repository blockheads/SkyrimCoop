#pragma once
#include <NoCopyMove.h>
#include <Values/Holdings.h>
#include <party/OwnershipTypes.h>
#include <span>

struct BGSBaseAlias;
struct ExtraDataList;
struct TESObjectREFR;
namespace Coop::Native
{
using AliasSelector = SubjectId (*)(std::span<const AliasFact>);
void SetAliasSelector(AliasSelector aSelect);
[[nodiscard]] uint32_t DropAlias(const Quantity& aStack, const DropSite& aSite);
// No aliases (or only the player's returned drop) is an engaged, zero id.
[[nodiscard]] std::optional<SubjectId> ReadAlias(const ExtraDataList& aList);
// A lying item, held through each engine call. HeldObject is its opposite: it leaves every item out.
class HeldItem
{
  public:
    explicit HeldItem(uint32_t aHandle);
    NO_COPY_MOVE(HeldItem);
    ~HeldItem();
    [[nodiscard]] TESObjectREFR* Get() const&;
    [[nodiscard]] TESObjectREFR* Get() const&& = delete;

  private:
    TESObjectREFR* m_ref{};
};
// Between frames only. Adds a displayed role's alias to a lying item's list and runs nothing else of the fill.
void BindItem(const HeldItem& aItem, BGSBaseAlias& aAlias);
// The item BindItem gave this alias to. This game's quest has an empty slot for it.
[[nodiscard]] TESObjectREFR* BoundItem(SubjectId aAlias);
} // namespace Coop::Native
