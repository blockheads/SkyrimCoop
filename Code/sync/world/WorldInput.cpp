#include <world/WorldInput.h>
#include <world/rules/Activation.h>

namespace Coop
{
PressStep WorldInput::Press(const Activation& aPress)
{
    const auto step = DecidePress(aPress, m_host);
    if (step == PressStep::Predict && aPress.kind == ObjectKind::Lever)
        m_events.Post(PredictedPull{aPress.form});
    if (step == PressStep::Order || step == PressStep::Predict)
        m_events.Post(ObjectUse{{}, {aPress.form}, ObjectVerb::Activate, {}, aPress.base, aPress.open});
    return step;
}

void WorldInput::Unlock(uint32_t aForm, uint8_t aLevel)
{
    if (!m_host)
        m_events.Post(ObjectUse{{}, {aForm}, ObjectVerb::Unlock, {}, 0, false, aLevel});
}

void WorldInput::Lid(uint32_t aForm, bool aOpen, bool aPlayer)
{
    if (m_host)
        return;
    // The lid can close when its menu closes, outside the original activation.
    if (aOpen)
    {
        if (!aPlayer || m_lid.exchange(aForm) == aForm)
            return;
    }
    else
    {
        auto expected = aForm;
        if (!m_lid.compare_exchange_strong(expected, 0))
            return;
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

void WorldInput::Changed(uint32_t aForm, uint32_t aFields)
{
    if (m_host && aFields)
        m_events.Post(ObjectDirty{aForm, aFields});
    else if (!m_host && (aFields & ObjectOpen) && aForm == m_lid.load())
        m_events.Post(ObjectDirty{aForm, ObjectOpen});
}

void WorldInput::Created(ObjectAddress aObject)
{
    if (aObject.form >= 0xff000000 && aObject.handle)
        m_events.Post(ObjectBirth{aObject});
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
