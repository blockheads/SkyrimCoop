#pragma once
#include <holders/HolderTypes.h>
#include <inventory/InventoryTypes.h>
#include <optional>

struct MenuOpenCloseEvent;
struct TESForm;
struct TESObjectREFR;

namespace Coop::Native
{
class ActorCopies;
[[nodiscard]] std::optional<LootOwner> LootSource(const TESObjectREFR* apOwner, const ActorCopies& aActors);

// Both UI passes borrow item lists. Their callbacks can also run on the main thread.
void MenuReader(bool aBegin);
void ForgetHolderMenu();
void GiftWindowChanged(const MenuOpenCloseEvent* apEvent);
[[nodiscard]] bool MatchesGiftFilter(uint32_t aFilter, TESForm* apItem);
[[nodiscard]] bool ReadingMenu();
[[nodiscard]] OpenBag OpenItemMenu();
[[nodiscard]] bool CanEditPlayerBag();
[[nodiscard]] bool PlayerBagAvailable();
} // namespace Coop::Native
