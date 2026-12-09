#pragma once

#include <core/Listen.h>
#include <dialogue/IDialogueBridge.h>
#include <Structs/DialogueMessages.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <NoCopyMove.h>

struct World;
struct UpdateEvent;
struct DisconnectedEvent;
struct TransportService;
struct NotifyDialogueOpen;
struct NotifyDialoguePicked;
struct NotifyDialogueClosed;
struct NotifyDialogueList;

/**
 * @brief This game's side of the party's conversation (HostDialogue decides; docs/design/shared-dialogue.md), the
 * part every game runs: the conversation it is in, joining it (its menu open on the NPC) and leaving it, the party's
 * list in its menu (every player's options, tagged with who can say them) and its player's picks, which the host's
 * game says. The host's game runs the conversation and builds each step's lists (sync/dialogue/HostConversation), a
 * guest's asks the host (sync/dialogue/GuestDialogue): each plugs in as the role while it exists.
 */
struct DialogueService
{
    // What the host's game or a guest's adds. The engine's questions go to it (IDialogueBridge::Filters).
    struct Role
    {
        virtual ~Role() = default;
        // Before the player's conversation with an actor starts; false stops it.
        virtual bool OnStartAsked(uint32_t aActorFormId, bool aForceGreet) noexcept = 0;
        // The player talks to an actor; true: handled here (a join).
        virtual bool OnTalk(uint32_t aActorFormId) noexcept = 0;
        // The conversation runs on this game without its menu (the host's).
        [[nodiscard]] virtual bool RunsWithoutMenu() const noexcept = 0;
        // A player pressed through the NPC's line, this game's unless the host's own press.
        virtual void OnLineSkipped() noexcept {}
        // The engine has built a list and shows it (any thread): the options to show instead (none: its own).
        virtual std::optional<std::vector<IDialogueBridge::Option>> OnListBuilt() noexcept { return std::nullopt; }
        // An actor's line runs its script (any thread): the player character it runs for (0: this game's).
        virtual uint32_t LineFor(uint32_t /*aSpeakerFormId*/) noexcept { return 0; }
        // The speaker looks at the player it talks to (any thread): that player's character (0: this game's).
        virtual uint32_t LookAt(uint32_t /*aSpeakerFormId*/) noexcept { return 0; }
        // The engine builds a list (any thread): the other players' characters to judge it for too.
        virtual std::vector<uint32_t> Judged() noexcept { return {}; }
        virtual void OnOpen(const NotifyDialogueOpen&) noexcept {}
        // aOwnLine: this game's player says it.
        virtual void OnPicked(const NotifyDialoguePicked&, uint32_t /*aTopic*/, uint32_t /*aInfo*/, bool /*aOwnLine*/) noexcept {}
        virtual void OnClosed() noexcept {}
        // Each update, after the shared part, with the menu's state and the speaker this game talks to.
        virtual void OnUpdate(bool /*aMenuOpen*/, uint32_t /*aSpeaker*/) noexcept {}
    };

    DialogueService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, IDialogueBridge& aBridge) noexcept;
    ~DialogueService() noexcept;

    NO_COPY_MOVE(DialogueService);

    // The role while it exists (null: none, offline).
    void SetRole(Role* apRole) noexcept;

    [[nodiscard]] IDialogueBridge& Bridge() noexcept { return m_bridge; }
    [[nodiscard]] TransportService& Transport() noexcept { return m_transport; }
    // The conversation this game knows of (0: none), its NPC's session id and step.
    [[nodiscard]] uint32_t Conversation() const noexcept { return m_conversation; }
    [[nodiscard]] uint32_t NpcSessionId() const noexcept { return m_npcSessionId; }
    [[nodiscard]] uint32_t Step() const noexcept { return m_step; }
    [[nodiscard]] bool Joined() const noexcept { return m_joined; }
    // In the party's conversation, its menu open or suspended.
    [[nodiscard]] bool InConversation() const noexcept { return m_pRole && m_joined && m_conversation; }
    // A menu for this game's player opens (PickerMenus): the dialogue menu closes, the conversation stays.
    void Suspend() noexcept;
    // That menu closed: the dialogue menu comes back, if the conversation is still on.
    void Resume() noexcept;
    // This game's menu opens on the NPC (a guest's on its copy): in it from now, until it opens or comes to nothing.
    void Opening() noexcept;
    // A new conversation of the host's own, before the host's rules give it an id.
    void Restart() noexcept;
    // Closes this game's menu, once: a second start of the SWF's fade-out restarts it.
    void CloseMenu() noexcept;
    // The copy with this form id's session id (none: not a copy).
    [[nodiscard]] std::optional<uint32_t> CopySessionId(uint32_t aFormId) const noexcept;
    // The party's list for the current step (none: not here yet).
    [[nodiscard]] std::optional<std::vector<IDialogueBridge::Option>> PartyList() const noexcept;

private:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnOpen(const NotifyDialogueOpen& acMessage) noexcept;
    void OnPicked(const NotifyDialoguePicked& acMessage) noexcept;
    void OnClosed(const NotifyDialogueClosed& acMessage) noexcept;
    void OnList(const NotifyDialogueList& acMessage) noexcept;
    void OnHighlight(const NotifyDialogueHighlight& acMessage) noexcept;
    void OnSkip(const NotifyDialogueSkip& acMessage) noexcept;
    // This game's player pressed through the line: every game moves on with it.
    void OnSkipAsked() noexcept;
    // This game's highlight moved: W and S move the others' menus, the mouse only this one; another's move shows here
    // once its list does.
    void SyncHighlight() noexcept;
    void SendHighlight(uint32_t aIndex) noexcept;
    // A refused click has already hidden the SWF list; restore it on the next update.
    void RestoreList(uint32_t aIndex) noexcept;
    // The player clicked an option: it goes to the host when it is the player's own (true: the menu never says it).
    bool OnPickAsked(uint32_t aIndex) noexcept;
    // The party's list in an open menu, once per step.
    void ShowPartyList() noexcept;

    World& m_world;
    TransportService& m_transport;
    IDialogueBridge& m_bridge;
    Role* m_pRole = nullptr;

    uint32_t m_conversation{};
    uint32_t m_npcSessionId{};
    uint32_t m_step{};
    bool m_joined{}; // in it: this game's menu is open on its NPC, the join sent
    bool m_opening{};
    uint32_t m_openingFrames{};
    bool m_menuOpen{};
    bool m_suspended{}; // a picker's menu is up or on its way: the conversation stays without the menu
    bool m_resuming{};
    bool m_closing{}; // its close asked for, the menu still fading out
    // The party's list for a step (this game's form ids, its names in the text), and which step its menu shows.
    uint32_t m_listStep{};
    std::vector<IDialogueBridge::Option> m_list;
    std::vector<std::vector<uint32_t>> m_listPlayers; // each option's: who can say it (none: everyone)
    bool m_listChoices{};
    uint32_t m_shownStep{};
    // The highlight this game's menu last showed, and another game's waiting for this menu's list (step, index).
    std::optional<uint32_t> m_highlight;
    // Where the cursor was last frame, and the frames since it last moved (a hover is this menu's own).
    std::optional<std::pair<float, float>> m_cursor;
    uint32_t m_framesSinceCursorMoved = UINT32_MAX;
    bool m_hovered{}; // the menu's highlight is this player's hover, until the party's moves it
    std::optional<std::pair<uint32_t, uint32_t>> m_pendingHighlight;
    uint32_t m_highlightSeq = 0; // this menu's moves sent
    // The step's pick while the NPC answers it: a menu joining before the next list shows it.
    std::string m_pickedText;
    uint32_t m_pickedShownStep{};

    std::vector<entt::scoped_connection> m_connections;
};
