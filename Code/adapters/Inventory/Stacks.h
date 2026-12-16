#pragma once
#include <NoCopyMove.h>
#include <holders/HolderTypes.h>

struct EnchantmentItem;
struct MagicItem;
struct ExtraDataList;
struct TESForm;
struct TESBoundObject;
struct TESObjectREFR;

namespace Coop::Native
{
// Shared with spell landings. A created enchantment returns one manager reference.
[[nodiscard]] bool ReadEffects(const MagicItem& aMagic, std::vector<StackEffect>& aEffects);
[[nodiscard]] EnchantmentItem* Enchantment(const StackKey& aItem);

// Read values while Skyrim owns the list. Neither the list nor a reference escapes the call.
[[nodiscard]] std::optional<Quantity> Stack(const TESForm& aBase, ExtraDataList* apList);
[[nodiscard]] bool PlainStack(const StackKey& aItem);
// Resolve an existing recipe for inspection. Only an add can create a missing recipe.
// 36167/8 return a temporary reference which lives through the native operation.
class StackBase
{
  public:
    explicit StackBase(const StackKey& aItem, const TESObjectREFR* apSource = nullptr);
    ~StackBase();
    NO_COPY_MOVE(StackBase);
    [[nodiscard]] TESBoundObject* Get() const
    {
        return m_base;
    }

  private:
    TESBoundObject* m_base{};
    bool m_created{};
};

[[nodiscard]] Bag ReadBag(ItemId aBase = {});
[[nodiscard]] bool HeldBase(const TESForm& aForm);
void ReadHolderStacks(const TESObjectREFR& aRef, Bag& aItems, std::vector<Quantity>& aBindings,
                      HolderStack (*aClassify)(const StackKey&));

// Borrow the base and its list together for one immediate 16059 call. Re-read after every edit.
struct StackRemoval
{
    TESBoundObject* base{};
    ExtraDataList* list{};
    int32_t count{};
};
[[nodiscard]] StackRemoval FindRemoval(const TESObjectREFR& aSource, const StackKey& aItem);

[[nodiscard]] bool ReadingItems();
// A decorated add takes ownership of a new list. A spawned reference already has one.
// Resolve all forms before writing either.
[[nodiscard]] ExtraDataList* MakeStackList(const StackKey& aItem, int32_t aCount, ExtraDataList* apExisting = nullptr);
int32_t ChangeStack(const StackKey& aItem, int32_t aDelta);
} // namespace Coop::Native
