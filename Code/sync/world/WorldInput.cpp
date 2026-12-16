#include <world/WorldInput.h>
#include <world/rules/Activation.h>
#include <world/rules/Console.h>
#include <world/rules/Visuals.h>

namespace Coop
{
PressStep WorldInput::Press(const Activation& aPress)
{
    const auto plan = StartPress(aPress, m_host);
    if (plan.predict)
        m_events.Post(PredictedPull{aPress.form});
    if (plan.order)
        m_events.Post(ObjectUse{{}, {aPress.form}, ObjectVerb::Activate, {}, aPress.base, aPress.open});
    return plan.step;
}

void WorldInput::FinishLocal(const Activation& aBefore, const Activation& aAfter)
{
    const auto result = FinishActivation(m_host, aBefore, aAfter);
    if (result.unlock)
        m_events.Post(*result.unlock);
    if (result.lid)
        Lid(aBefore.form, *result.lid);
}

void WorldInput::Lid(uint32_t aForm, bool aOpen)
{
    auto previous = m_lid.load();
    for (;;)
    {
        const auto change = ChangeLid(m_host, previous, aForm, aOpen);
        if (!change.report)
            return;
        if (m_lid.compare_exchange_weak(previous, change.next))
            break;
    }
    m_events.Post(ObjectUse{{}, {aForm}, ObjectVerb::Lid, {}, 0, aOpen});
}

void WorldInput::Closed(uint32_t aForm)
{
    m_lid.compare_exchange_strong(aForm, 0);
}

void WorldInput::Damage(uint32_t aForm, float aHealth)
{
    if (!m_host)
        m_events.Post(ObjectUse{{}, {aForm}, ObjectVerb::Damage, {}, 0, false, 0, aHealth});
}

bool WorldInput::Console(const WorldCommand& aEdit, bool aLeveledNpc)
{
    if (NativePlacement(m_host, aLeveledNpc))
        return false;
    m_events.Post(aEdit);
    return true;
}

void WorldInput::Loaded(uint32_t aCell)
{
    m_events.Post(LoadedCell{aCell});
}

void WorldInput::Changed(uint32_t aForm, uint32_t aFields)
{
    if (const auto fields = ObserveDirty(m_host, aForm, aFields, m_lid.load()))
        m_events.Post(ObjectDirty{aForm, fields});
}

void WorldInput::Visual(VisualCue aCue)
{
    if (CaptureVisual(m_host, aCue))
        m_events.Post(std::move(aCue));
}

void WorldInput::Wrote(GlobalWrite aWrite)
{
    if (aWrite.form && aWrite.form < 0xff000000)
        m_events.Post(aWrite);
}

void WorldInput::Created(ObjectAddress aObject, ObjectOrigin aOrigin)
{
    if (aObject.form >= 0xff000000 && aObject.handle)
        m_events.Post(ObjectBirth{aObject, aOrigin});
}

void WorldInput::Animate(uint32_t aForm, std::string aEvent)
{
    if (m_host && SendClip(aEvent))
        m_events.Post(ObjectClip{{aForm}, std::move(aEvent)});
}

void WorldInput::Touch(const TrapTouch& aTouch)
{
    if (!m_host)
        m_events.Post(aTouch);
}

void WorldInput::Blow(const TrapBlow& aHit)
{
    if (m_host)
        m_events.Post(aHit);
}
} // namespace Coop
