#pragma once
#include <holders/HolderTypes.h>
#include <optional>

struct TESForm;
struct TESObjectREFR;

namespace Coop::Native
{
class ActorCopies;
[[nodiscard]] std::optional<LootOwner> LootSource(const TESObjectREFR* apOwner, const ActorCopies& aActors);

// Both UI passes borrow item lists. Their callbacks can also run on the main thread.
void MenuReader(bool aBegin);
void ForgetHolderMenu();
[[nodiscard]] bool MatchesGiftFilter(uint32_t aFilter, TESForm* apItem);
[[nodiscard]] bool ReadingMenu();
[[nodiscard]] bool CanEditPlayerBag();
[[nodiscard]] bool PlayerBagAvailable();
} // namespace Coop::Native
