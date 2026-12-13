#include <world/WorldInput.h>
#include <world/rules/Activation.h>
#include <world/rules/Console.h>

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

void WorldInput::FinishLocal(const Activation& aBefore, const Activation& aAfter)
{
    if (m_host || aBefore.form != aAfter.form || aBefore.base != aAfter.base)
        return;
    // A key or lockpick can also open the target in the same native call. Send the unlock before a lid.
    if (aBefore.locked && !aAfter.locked)
        m_events.Post(ObjectUse{{}, {aBefore.form}, ObjectVerb::Unlock, {}, aBefore.base, aAfter.open, aBefore.level});
    if (aBefore.kind == ObjectKind::Chest && aBefore.open != aAfter.open)
        Lid(aBefore.form, aAfter.open);
}

void WorldInput::Lid(uint32_t aForm, bool aOpen)
{
    if (m_host)
        return;
    // The lid can close when its menu closes, outside the original activation.
    if (aOpen)
    {
        if (m_lid.exchange(aForm) == aForm)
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

bool WorldInput::Console(std::string_view aFunction, std::string_view aLine, uint32_t aTarget,
                         bool (*aLeveledNpc)(uint32_t))
{
    const auto edit = ConsoleEdit(aFunction, aLine, aTarget);
    if (!edit)
        return false;
    const bool list = edit->op == WorldOp::Place && aLeveledNpc && aLeveledNpc(edit->form);
    if (NativePlacement(m_host, list))
        return false;
    m_events.Post(*edit);
    return true;
}

void WorldInput::Loaded(uint32_t aCell)
{
    m_events.Post(LoadedCell{aCell});
}

void WorldInput::Changed(uint32_t aForm, uint32_t aFields)
{
    if (m_host && aFields)
        m_events.Post(ObjectDirty{aForm, aFields});
    else if (!m_host && (aFields & ObjectOpen) && aForm == m_lid.load())
        m_events.Post(ObjectDirty{aForm, ObjectOpen});
}

void WorldInput::Visual(VisualCue aCue)
{
    if (m_host && aCue.target && (aCue.form || !aCue.subgraph.empty()))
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
