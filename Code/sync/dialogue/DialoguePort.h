#pragma once
#include <copy/CopyTypes.h>
#include <dialogue/DialogueTypes.h>
#include <span>

namespace Coop
{
class DialoguePort
{
  public:
    virtual ~DialoguePort() = default;
    [[nodiscard]] virtual bool Bind(const CopyView& aActors, std::span<const ActorSource> aSources, ActorLife aSpeaking) = 0;
    virtual void Reset(bool aReplaced) = 0;

    // The host alone runs the conversation.
    [[nodiscard]] virtual std::optional<float> Distance(ActorLife aSpeaker, ActorLife aPlayer) = 0;
    virtual void Face(const LineCause& aCause) = 0;
    [[nodiscard]] virtual bool Start(const LineCause& aCause, bool aForced) = 0;
    [[nodiscard]] virtual DialogueReading Read(ActorLife aSpeaker) = 0;
    [[nodiscard]] virtual bool Say(const LineCause& aCause) = 0;
    virtual void Skip() = 0;
    virtual void End() = 0;
    // Skyrim refuses a forced greeting while the last speaker is still leaving: it is gone after this.
    virtual void Release() = 0;

    // Each game's own screen and copies.
    [[nodiscard]] virtual DialogueScreen Screen() = 0;
    virtual void CloseWindows() = 0;
    [[nodiscard]] virtual bool Open(const Conversation& aCurrent) = 0;
    virtual void Hide() = 0;
    [[nodiscard]] virtual bool List(const Conversation& aCurrent, bool aRefill) = 0;
    virtual void Listen() = 0;
    [[nodiscard]] virtual bool Answer(std::string_view aText) = 0;
    virtual void Display(const DialogueDisplay& aDisplay) = 0;
    virtual void Highlight(uint32_t aRow) = 0;
    virtual void Hear(const NpcSpeech& aSpeech) = 0;
};
} // namespace Coop
