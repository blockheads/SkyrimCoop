#pragma once
#include <ChatMessageTypes.h>
#include <PartySize.h>
#include <Values/Identity.h>
#include <Wire/Archive.h>

namespace Coop
{
inline constexpr uint32_t kDialogueRows = 64;
inline constexpr uint32_t kDialogueText = 2048;

// A response can change without a new list (Invisible Continue), and a list without a new pick.
struct DialogueTurn
{
    ActionId conversation{};
    uint32_t step{}, list{}, response{};
    template <class T> void Fields(T& a) noexcept
    {
        a(conversation, step, list, response);
    }
    bool operator==(const DialogueTurn&) const = default;
};

enum class DialogueAction : uint8_t
{
    Talk,
    Force,
    Leave,
    Highlight,
    Pick,
    Skip
};

struct DialogueVote
{
    DialogueAction action{};
    ActorLife player{}, speaker{};
    DialogueTurn turn{};
    uint32_t row{}, topic{}, greeting{};
    template <class T> void Fields(T& a) noexcept
    {
        a(action, player, speaker, turn, row, topic, greeting);
    }
    bool operator==(const DialogueVote&) const = default;
};

// Plugin forms in the shared load order. The actor speaking is always identified by life.
struct DialogueLine
{
    uint32_t topic{}, info{}, quest{};
    std::string text;
    bool neverSaid{};
    template <class T> void Fields(T& a) noexcept
    {
        a(topic, info, quest, Wire::Blob(text, kDialogueText), neverSaid);
    }
    bool operator==(const DialogueLine&) const = default;
};

struct DialogueRow
{
    DialogueLine line;
    std::vector<PlayerId> eligible;
    template <class T> void Fields(T& a) noexcept
    {
        a(line, Wire::List(eligible, kMaxPartyPlayers));
    }
    bool operator==(const DialogueRow&) const = default;
};

struct Conversation
{
    DialogueTurn turn;
    ActorLife speaker{};
    PlayerId target{};
    uint32_t greeting{}, highlight{}, highlightChange{};
    bool forced{}, choices{}, goodbye{};
    std::vector<PlayerId> participants;
    std::vector<DialogueRow> rows;
    std::string picked;
    template <class T> void Fields(T& a) noexcept
    {
        a(turn, speaker, target, greeting, highlight, highlightChange, forced, choices, goodbye,
          Wire::List(participants, kMaxPartyPlayers), Wire::List(rows, kDialogueRows),
          Wire::Blob(picked, kDialogueText));
    }
    bool operator==(const Conversation&) const = default;
};

struct ConversationUpdate
{
    Conversation current;
    bool restore{}; // A refused click spent the menu's pick lock.
    bool interrupt{};
    ActionId revision{}; // Includes a close, whose current conversation is empty.
    template <class T> void Fields(T& a) noexcept
    {
        a(current, restore, interrupt, revision);
    }
    bool operator==(const ConversationUpdate&) const = default;
};

enum class SpeechPart : uint8_t
{
    Voice,
    Subtitle,
    Stop
};

struct NpcSpeech
{
    ActorLife speaker{};
    SpeechPart part{};
    std::string text;
    bool force{};
    template <class T> void Fields(T& a) noexcept
    {
        a(speaker, part, Wire::Blob(text, kDialogueText), force);
    }
    bool operator==(const NpcSpeech&) const = default;
};
} // namespace Coop
