#pragma once

#include <Messages/WorldState.h>

#include <optional>


// A container's count of the item now (not an actor's), as a kItems change in session ids; none for an actor, a
// reference the game created (0xFF ids) or no container. HostEngine and GuestEngine.
[[nodiscard]] std::optional<ObjectChange> ReadContainerItems(uint32_t aObjectFormId, uint32_t aItemFormId) noexcept;

struct TESObjectREFR;

// Everything a world container holds, as a kContents change; none for an actor, a created reference or no container.
// Items of a mod the session lacks, or created ones, are left out.
[[nodiscard]] std::optional<ObjectChange> ReadContainerContents(const TESObjectREFR& acObject) noexcept;
// Makes the container hold exactly those (anything else it holds goes), raising nothing (SetContainerCount).
bool ApplyContainerContents(TESObjectREFR& aObject, const ObjectChange& acChange) noexcept;

struct TESBoundObject;
struct ExtraDataList;

// The container's stacks of the item with extra data (an enchantment, tempering, a name...), each its count.
[[nodiscard]] std::vector<Inventory::Entry> ReadContainerStacks(const TESObjectREFR& acObject, TESBoundObject& aItem) noexcept;
// Makes the container hold aCount of the item, acStacks of them with their extra data (the rest plain), raising
// nothing; false for no container, or an open item menu still reading it (ItemMenuWatch: its caller tries again).
bool SetContainerStacks(TESObjectREFR& aObject, TESBoundObject& aItem, int32_t aCount, const std::vector<Inventory::Entry>& acStacks) noexcept;
// Names up to aCount of the item where they are (an alias's list, else a worn or favorite one, never a quest object's or
// a named one), keeping their marks; how many it named.
int32_t TagStackInPlace(TESObjectREFR& aHolder, TESBoundObject& aItem, const char* acpName, int32_t aCount) noexcept;
// The holder's list of the item named acName (a party copy's "[Q] " stack), or none.
[[nodiscard]] ExtraDataList* FindNamedList(TESObjectREFR& aHolder, TESBoundObject& aItem, const std::string& acName) noexcept;
// An actor carries aCount of the item, acStacks of them with their extra data (worn flags and charge aside): only the
// stacks that differ removed (by their own lists) or added, then the plain count; raising nothing. False as
// SetContainerStacks.
bool SetCarriedStacks(TESObjectREFR& aActor, TESBoundObject& aItem, int32_t aCount, const std::vector<Inventory::Entry>& acStacks) noexcept;
// A kItems change applied: SetContainerStacks with its count and stacks.
bool ApplyContainerItems(TESObjectREFR& aObject, const ObjectChange& acChange) noexcept;
