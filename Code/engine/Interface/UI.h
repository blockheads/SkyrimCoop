#pragma once

#include <BSCore/BSSpinLock.h>
#include <BSCore/BSTHashMap.h>
#include <mutex>
#include <Misc/BSFixedString.h>
#include <Primitives.h>

struct IMenu;
struct MenuOpenCloseEvent;
template <class T> struct EventDispatcher;

struct UIMessage
{
    enum UI_MESSAGE_TYPE
    {
        kUpdate = 0,
        kShow = 1,
        kReshow = 2,
        kHide = 3,
        kForceHide = 4,

        kScaleformEvent = 6,  // BSUIScaleformData
        kUserEvent = 7,       // BSUIMessageData
        kInventoryUpdate = 8, // InventoryUpdateData
        kUserProfileChange = 9,
        kMUStatusChange = 10,
        kResumeCaching = 11,
        kUpdateController = 12,
        kChatterEvent = 13
    };

    BSFixedString menu;
    UI_MESSAGE_TYPE eType;
    uint32_t pad0C;
    void* data;
    bool isPooled;
    uint8_t pad19;
    uint16_t pad1A;
    uint32_t pad1C;
};

// A UI message's data holding one value (CommonLibSSE-NG BSUIMessageData), made by the engine's factory.
struct BSUIMessageData
{
    void* vtable;           // 00, IUIMessageData
    uint8_t unk08[0x8];     // 08
    void* str;              // 10, BSString*
    BSFixedString fixedStr; // 18
    union
    {
        bool b;
        uint32_t u;
        float f;
        void* p;
    } data; // 20
};

static_assert(offsetof(BSUIMessageData, data) == 0x20);
static_assert(sizeof(BSUIMessageData) == 0x28);

// kInventoryUpdate's data (CommonLibSSE-NG InventoryUpdateData), made by 52849; read by 51126 case 8.
struct InventoryUpdateData
{
    void* vtable;           // 00, IUIMessageData
    uint8_t unk08[0x8];     // 08
    uint32_t inventoryRef;  // 10, a reference handle
    uint32_t pad14;         // 14
    const void* updateObj;  // 18, TESBoundObject*: null rebuilds the whole list
};
static_assert(offsetof(InventoryUpdateData, inventoryRef) == 0x10);
static_assert(offsetof(InventoryUpdateData, updateObj) == 0x18);
static_assert(sizeof(InventoryUpdateData) == 0x20);

// The engine's UI message queue (CommonLibSSE-NG UIMessageQueue): menus act on its messages in the UI update.
struct UIMessageQueue
{
    static UIMessageQueue* Get() noexcept;
    // A BSUIMessageData from the engine's message data factory (CreateUIMessageData 35855, SKSE's name); the queue
    // owns it once added.
    [[nodiscard]] static BSUIMessageData* CreateData() noexcept;

    // Queues a message for the menu (AddMessage 13631).
    void AddMessage(const BSFixedString& acMenu, UIMessage::UI_MESSAGE_TYPE aType, BSUIMessageData* apData) noexcept;
};

class UI
{
public:
    static UI* Get();

    // Its menus opening and closing (CommonLibSSE-NG: UI's BSTEventSource<MenuOpenCloseEvent> base at 0x8).
    EventDispatcher<MenuOpenCloseEvent>* MenuOpenCloseSource() noexcept;

    [[nodiscard]] bool GetMenuOpen(const BSFixedString& acName) const;

    IMenu* FindMenuByName(const BSFixedString& acName);
    BSFixedString* LookupMenuNameByInstance(IMenu* apMenu);


    using TCreate = IMenu*(UIMessage*);

    struct UIMenuEntry
    {
        IMenu* spMenu; // Actually a scaleform ptr TODO: reverse that stuff.
        TCreate* create;
    };

    char pad_0[0x110]; // Too lazy to reverse inheritance for now.

    // All currently opened menus
    GameArray<IMenu*> menuStack;

    // A map of name to the entry, the game will only create the menu instance
    // if the menu is opened, and frees it otherwise.
    creation::BSTHashMap<BSFixedString, UIMenuEntry> menuMap;

    // ProcessMessages (82082) and AdvanceMovies (82083) both hold this while accessing the stack.
    BSSpinLock menuLock;
    [[nodiscard]] auto TryMenus() { return std::unique_lock(menuLock, std::try_to_lock); }
    [[nodiscard]] uint32_t PausingMenus() const noexcept; // requires menuLock
    // These offsets are a bit unreliable.
    //
    //
    // char pad_2[0x18];
    uint32_t numPausesGame;                // 160 (= 0) += 1 if (imenu->flags & 0x00001)
    uint32_t numItemMenus;                 // 164 (= 0) += 1 if (imenu->flags & 0x02000)
    uint32_t numDisablePauseMenu;          // 168 (= 0) += 1 if (imenu->flags & 0x00080)
    uint32_t numAllowSaving;               // 16C (= 0) += 1 if (imenu->flags & 0x00800)
    uint32_t numDontHideCursorWhenTopmost; // 170 (= 0) += 1 if (imenu->flags & 0x04000)
    uint32_t numCustomRendering;           // 174 (= 0) += 1 if (imenu->flags & 0x08000)
    uint32_t numApplicationMenus;          // 178 (= 0) += 1 if (imenu->flags & 0x20000)
    bool modal;                            // 17C (= 0)  = 1 if (imenu->flags & 0x00010)
    uint8_t pad17D;
    uint16_t pad17E;
    char pad_180[0x1C0 - 0x180];
    bool menuSystemVisible;
    bool closingAllMenus;
    uint16_t pad1C2;
    uint32_t pad1C4;
};

// intellisense is too dumb but the compiler knows.
static_assert(sizeof(UI) == 0x1C8);
static_assert(offsetof(UI, menuLock) == 0x158);
static_assert(offsetof(UI, numPausesGame) == 0x160);
