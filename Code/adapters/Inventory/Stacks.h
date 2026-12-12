#pragma once
#include <Values/Holdings.h>

struct ExtraDataList;
struct TESForm;

namespace Coop::Native
{
// Read values while Skyrim owns the list. Neither the list nor a reference escapes the call.
[[nodiscard]] std::optional<Quantity> Stack(const TESForm& aBase, ExtraDataList* apList);
[[nodiscard]] Bag ReadBag(ItemId aBase = {});
[[nodiscard]] bool ReadingItems();
// A decorated add takes ownership of the list. Resolve all forms before allocating it.
[[nodiscard]] ExtraDataList* MakeStackList(const StackKey& aItem, int32_t aCount);
void ChangeStack(const StackKey& aItem, int32_t aDelta);
} // namespace Coop::Native
