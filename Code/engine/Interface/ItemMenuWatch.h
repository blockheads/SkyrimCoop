#pragma once

#include <NoCopyMove.h>
#include <cstdint>

struct IMenu;
struct UIMessage;
struct TESObjectREFR;

// The open item menus list their holders' stacks by those stacks' own lists (docs/re/systems/item-menus.md). A change
// to a listed holder is noted on any thread; the UI's message pass rebuilds the menu before its callbacks read the list.
namespace ItemMenuWatch
{
enum class Kind : uint8_t
{
    Container,
    Barter,
    Inventory,
};

// The menu's kShow (it lists from now on) or kHide / kForceHide (before the engine frees its list), on the UI's thread.
void Shown(Kind aKind, IMenu* apMenu) noexcept;
void Hidden(Kind aKind) noexcept;
// Before the menu answers a message (51126, 50945): the first update that rebuilds it whole after our queued rebuild
// starts from no named forms, so the refill is the whole one.
void Arriving(Kind aKind, IMenu* apMenu, const UIMessage& acMessage) noexcept;

// Around a change to apHolder's stacks, ours or the engine's (RemoveItem 16059, unequip 38934, outfit reset 418622,
// ResetInventory 37322), on any thread: when an open item menu lists it, the change waits for the UI's call in
// progress (ItemMenuGate) and the menu is noted before and after it. Reads no engine memory but apHolder's id and type.
class Change
{
public:
    explicit Change(const TESObjectREFR* apHolder) noexcept;
    ~Change();
    NO_COPY_MOVE(Change);

private:
    // The engine call can run scripts and retire the holder before the second note.
    uint32_t m_form;
    bool m_container;
    bool m_counted{}; // listed: this thread's depth counts it
    bool m_gated{};   // the outermost listed change: holds the gate
};

// Around UI::ProcessMessages (82082) and the movies' advance (82083), where the menus' callbacks read their lists: waits
// for listed changes in flight, then each noted open menu is marked to rebuild its whole list (Update_Impl 51031).
class UiCall
{
public:
    UiCall() noexcept;
    ~UiCall();
    NO_COPY_MOVE(UiCall);

private:
    bool m_gated{}; // the outermost UI call on this thread: holds the gate
};
} // namespace ItemMenuWatch
