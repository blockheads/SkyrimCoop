#include <dialogue/PickerMenus.h>

bool PickerMenus::IsPickerMenu(std::string_view aName) noexcept
{
    return aName == "BarterMenu" || aName == "ContainerMenu" || aName == "GiftMenu";
}

PickerMenus::Do PickerMenus::Arrived(const ScriptCall& acCall, bool aDialogueMenuOpen, Clock::time_point aNow) noexcept
{
    if (m_step != Step::kIdle)
        return Do::kRefuse;
    m_call = acCall;
    m_until = aNow + kGiveUp;
    m_step = aDialogueMenuOpen ? Step::kHolding : Step::kOpening;
    return aDialogueMenuOpen ? Do::kSuspend : Do::kRun;
}

PickerMenus::Do PickerMenus::DialogueMenu(bool aOpen) noexcept
{
    if (m_step != Step::kHolding || aOpen)
        return Do::kNothing;
    m_step = Step::kOpening;
    return Do::kRun;
}

PickerMenus::Do PickerMenus::Menu(std::string_view aName, bool aOpening, bool aInConversation) noexcept
{
    if (!IsPickerMenu(aName))
        return Do::kNothing;
    switch (m_step)
    {
    case Step::kIdle:
        if (!aOpening || !aInConversation)
            return Do::kNothing;
        m_menu = aName;
        m_step = Step::kOpenHere;
        return Do::kSuspend;
    case Step::kHolding:
        return Do::kNothing;
    case Step::kOpening:
        if (!aOpening)
            return Do::kNothing;
        m_menu = aName;
        m_step = Step::kOpen;
        return Do::kNothing;
    case Step::kOpen:
    case Step::kOpenHere:
        if (aOpening || aName != m_menu)
            return Do::kNothing;
        const bool cOwed = m_step == Step::kOpen;
        m_step = Step::kIdle;
        return cOwed ? Do::kRelease : Do::kResume;
    }
    return Do::kNothing;
}

PickerMenus::Do PickerMenus::Tick(Clock::time_point aNow) noexcept
{
    return aNow >= m_until ? Failed() : Do::kNothing;
}

PickerMenus::Do PickerMenus::Failed() noexcept
{
    if (m_step != Step::kHolding && m_step != Step::kOpening)
        return Do::kNothing;
    m_step = Step::kIdle;
    return Do::kRelease;
}

void PickerMenus::Forget() noexcept
{
    m_step = Step::kIdle;
}
