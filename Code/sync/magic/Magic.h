#pragma once
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <core/Posted.h>
#include <core/Session.h>
#include <magic/MagicPort.h>
#include <set>

namespace Coop
{
class Magic
{
  public:
    Magic(Session& aSession, MagicPort* apPort) : m_session(aSession), m_port(apPort)
    {
    }
    void Update(GameLoop);
    void OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aView);
    void Leaving(GameLoop, ActorLife aCaster);
    void BeforeRetirement(GameLoop);
    [[nodiscard]] std::vector<SpellLanding> BetweenFrames(GameLoop, const CopyView& aView, uint64_t aNow);
    void Shutdown(GameLoop, const CopyView& aView, bool aReplaced);

  private:
    struct Input final : MagicCallbacks
    {
        Posted<MagicEvent> events;
        Posted<ActorLife> changed;
        void Post(MagicEvent aEvent) override
        {
            events.Post(std::move(aEvent));
        }
        void Changed(ActorLife aBody) override
        {
            changed.Post(aBody);
        }
    };
    struct Delivery
    {
        MagicEvent event;
        uint64_t until{};
    };
    struct Channel
    {
        HandCast cast;
        std::optional<ActorKey> binding;
        uint64_t check{};
    };
    struct Shown
    {
        ActorKey binding;
        std::vector<uint32_t> drawn;
        bool installed{};
        uint64_t check{};
    };
    void Observe(const CopyView& aView, uint64_t aNow);
    void Present(const CopyView& aView, uint64_t aNow);
    void Stop(SpellHand aHand);
    Session& m_session;
    MagicPort* m_port;
    std::shared_ptr<Input> m_input{std::make_shared<Input>()};
    SpellBook m_seen, m_copies;
    std::shared_ptr<const SpellBook> m_published;
    std::map<SpellHand, Channel> m_channels;
    std::map<SubjectId, Shown> m_shown;
    std::vector<HandCast> m_stop;
    std::vector<Shown> m_remove;
    std::vector<ActorLife> m_departed;
    std::vector<Delivery> m_pending;
    SubjectId m_cursor{};
    uint64_t m_scan{};
};
} // namespace Coop
