#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <dialogue/DialoguePort.h>
#include <dialogue/rules/Menu.h>

namespace Coop
{
class Dialogue
{
  public:
    Dialogue(Session& aSession, DialoguePort* apPort) : m_session(aSession), m_pPort(apPort)
    {
    }
    void Vote(const DialogueVote& aVote);
    void Depart(GameLoop, ActorLife aLocal);
    [[nodiscard]] const Conversation& Current() const
    {
        return m_current;
    }
    // Only an accepted forced interruption may close another menu.
    [[nodiscard]] bool OnNotice(GameLoop, const NotifyMessage& aNotice);
    [[nodiscard]] bool Present(GameLoop, ActorLife aLocal, const Conversation* apHost);
    void MissedFrame(GameLoop)
    {
        m_speech.clear();
        m_subtitle.reset();
    }
    void Shutdown(GameLoop, bool aReplaced);

  private:
    bool UpdateMenu(const DialogueScreen& aScreen);
    void Follow(const DialogueScreen& aScreen, ActorLife aLocal, bool aRemote);
    void Drawn();
    void Hide();
    Session& m_session;
    DialoguePort* m_pPort;
    Conversation m_current;
    // Both this reader and HostOutput::NewAction's counter belong to Game::Live.
    // A host load replaces both. Only the authenticated transport inbox survives.
    ActionId m_leaving{}, m_revision{};
    std::optional<NpcSpeech> m_subtitle;
    DialogueMenuState m_menu;
    std::vector<NpcSpeech> m_speech;
};
} // namespace Coop
