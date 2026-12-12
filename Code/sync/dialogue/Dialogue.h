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
    [[nodiscard]] const Conversation& Current() const
    {
        return m_current;
    }
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    [[nodiscard]] bool Present(GameLoop, ActorLife aLocal, const Conversation* apHost);
    void MissedFrame(GameLoop)
    {
        m_speech.clear();
    }
    void Shutdown(GameLoop, bool aReplaced);

  private:
    bool UpdateMenu(const DialogueScreen& aScreen);
    void Follow(const DialogueScreen& aScreen, ActorLife aLocal);
    void Drawn();
    void Hide();
    Session& m_session;
    DialoguePort* m_pPort;
    Conversation m_current;
    ActionId m_leaving{};
    DialogueMenuState m_menu;
    std::vector<NpcSpeech> m_speech;
};
} // namespace Coop
