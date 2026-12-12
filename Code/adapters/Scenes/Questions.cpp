#include <Interface/Menus/MessageBoxMenu.h>
#include <Misc/GameVM.h>
#include <Primitives.h>
#include <adapters/Scenes/PlayerScreen.h>
#include <atomic>
#include <mutex>
#include <utility>

namespace Coop::Native
{
class PlayerScreen::Choice final : public IMessageBoxCallback
{
  public:
    Choice(ActionId aId, const std::shared_ptr<ScriptGate>& aGate) : id(aId), gate(aGate)
    {
        refCount = 1;
    }
    void Run(uint8_t aButton) override
    {
        const auto active = gate.lock();
        answer = active && active->CanAct() ? static_cast<uint32_t>(aButton) : kNoButton;
    }
    void Drop()
    {
        if (!_InterlockedDecrement(reinterpret_cast<volatile long*>(&refCount)))
            delete this;
    }
    static constexpr uint32_t pending = 256;
    ActionId id;
    std::weak_ptr<ScriptGate> gate;
    std::atomic<uint32_t> answer{pending};
};

namespace
{
MessageText Borrow(const std::string& aText)
{
    const auto length = static_cast<uint16_t>(aText.size());
    return {aText.c_str(), length, static_cast<uint16_t>(length + 1)};
}

bool SameStack(BSScript::IVirtualMachine& aVm, WaitingStack aStack)
{
    auto& vm = reinterpret_cast<BSScript::VirtualMachine&>(aVm);
    const std::lock_guard lock(vm.runningStacksLock);
    for (const auto& row : vm.allRunningStacks)
        if (row.key == aStack.number)
            return row.value && reinterpret_cast<uintptr_t>(row.value) == aStack.instance;
    return false;
}
} // namespace

bool PlayerScreen::Open(const ScreenQuestion& aBox)
{
    const auto input = m_input();
    if (m_choice || !input || !input->CanAct())
        return false;
    const auto body = Borrow(aBox.box.text);
    std::vector<MessageText> rows;
    for (const auto& button : aBox.box.buttons)
        rows.push_back(Borrow(button.label));
    MessageButtons buttons;
    buttons.data = rows.data();
    buttons.length = buttons.capacity = static_cast<uint32_t>(rows.size());
    m_choice = new Choice(aBox.id, input);
    IMessageBoxCallback* callback = m_choice;
    ENGINE_FUNCTION(show, 442726);
    if (show(&body, &callback, 0, 25, 4, &buttons))
        return true;
    Close(aBox.id);
    return false;
}

std::optional<ScreenAnswer> PlayerScreen::Poll()
{
    if (!m_choice)
        return {};
    const auto answer = m_choice->answer.load();
    if (answer != Choice::pending)
        return ScreenAnswer{m_choice->id, answer};
    if (!MessageBoxes::Queued(m_choice))
        return ScreenAnswer{m_choice->id, kNoButton};
    return {};
}

void PlayerScreen::Close(ActionId aId)
{
    if (!m_choice || m_choice->id != aId)
        return;
    auto* choice = std::exchange(m_choice, nullptr);
    MessageBoxes::Dismiss(choice);
    choice->Drop();
}

void PlayerScreen::Resume(WaitingStack aStack, int32_t aAnswer)
{
    auto* game = GameVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    if (!vm || !SameStack(*vm, aStack) || !vm->IsWaitingOnLatent(aStack.number))
        return;
    BSScript::Variable result;
    result.Set(aAnswer);
    vm->ReturnFromLatent(aStack.number, result);
}
} // namespace Coop::Native
