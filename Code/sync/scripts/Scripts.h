#pragma once
#include <Values/CharacterSheet.h>
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <scripts/ScriptCallbacks.h>
#include <scripts/ScriptPort.h>

namespace Coop
{
// Borrowed only during frame publication.
struct ScriptProfile
{
    PlayerId player{};
    ActorLife body{};
    const Bag& bag;
    const CharacterSheet* sheet{};
    bool alive{true};
};

class Scripts
{
  public:
    Scripts(Session& aSession, PlayerId aHost, ActorLife aLocal, ScriptPort* apPort);
    [[nodiscard]] std::shared_ptr<ScriptCallbacks> Input() const
    {
        return m_input;
    }
    void Publish(GameLoop, const CopyView& aView, std::span<const ActorSource> aSources,
                 std::span<const ScriptProfile> aProfiles, uint64_t aVersion, int64_t aGold);
    void Submit(GameLoop);
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void Present(GameLoop, const CopyView& aView);

  private:
    Session& m_session;
    ScriptPort* m_port;
    std::shared_ptr<ScriptCallbacks> m_input;
    std::optional<ScriptMenu> m_open;
};
} // namespace Coop
