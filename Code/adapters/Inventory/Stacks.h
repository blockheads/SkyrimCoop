#pragma once
#include <Values/Holdings.h>

struct ExtraDataList;
struct TESForm;
struct TESBoundObject;
struct TESObjectREFR;

namespace Coop::Native
{
// Read values while Skyrim owns the list. Neither the list nor a reference escapes the call.
[[nodiscard]] std::optional<Quantity> Stack(const TESForm& aBase, ExtraDataList* apList);
[[nodiscard]] bool PlainStack(const StackKey& aItem);
// Use an existing list's actual base for removals. Only an add can create a missing recipe.
// 36167/8 return a temporary reference which lives through the native operation.
class StackBase
{
  public:
    explicit StackBase(const StackKey& aItem, const TESObjectREFR* apSource = nullptr);
    ~StackBase();
    StackBase(const StackBase&) = delete;
    StackBase& operator=(const StackBase&) = delete;
    [[nodiscard]] TESBoundObject* Get() const
    {
        return m_base;
    }

  private:
    TESBoundObject* m_base{};
    bool m_created{};
};

[[nodiscard]] Bag ReadBag(ItemId aBase = {});
[[nodiscard]] bool ReadingItems();
// A decorated add takes ownership of the list. Resolve all forms before allocating it.
[[nodiscard]] ExtraDataList* MakeStackList(const StackKey& aItem, int32_t aCount);
void ChangeStack(const StackKey& aItem, int32_t aDelta);
} // namespace Coop::Native
