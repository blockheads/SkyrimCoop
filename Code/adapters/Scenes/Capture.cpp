#include <Forms/BGSMessage.h>
#include <Interface/Menus/MessageBoxMenu.h>
#include <Primitives.h>
#include <adapters/Scenes/Capture.h>
#include <adapters/Scripts/Arguments.h>
#include <utility>

namespace Coop::Native
{
ScreenPath ScreenCapture::Read(uint32_t aCallback, const ScriptView& aView, ScriptArguments& aArgs, uint32_t aSelf)
{
    if (IsMessage(aCallback))
    {
        modal = aCallback == 55376;
        if (aCallback == 55255)
        {
            const auto* form = aSelf ? TESForm::GetById(aSelf) : nullptr;
            if (!form || form->formType != FormType::Message)
                return ScreenPath::Original;
            modal = static_cast<const BGSMessage*>(form)->IsMessageBox();
        }
        switch (source.Message(aView, modal))
        {
        case MessageRoute::Local:
            return ScreenPath::Original;
        case MessageRoute::Ignore:
            return ScreenPath::Posted;
        case MessageRoute::Relay:
            // Message.Show formats its text and tests its buttons once on this stack.
            if (aCallback == 55255)
                return ScreenPath::Format;
            if (modal)
                static_cast<void>(inbox.Ask(source, {}, {aArgs.Text(), {{"OK"}}}));
            else
                inbox.Post(source, {.op = ScreenOp::Notice, .text = aArgs.Text()});
            return ScreenPath::Posted;
        }
    }
    ScreenEffect effect;
    switch (aCallback)
    {
    case 55256:
        effect = {.op = ScreenOp::Help,
                  .flags = aArgs.Number(3),
                  .form = aSelf,
                  .strength = aArgs.Scalar(1),
                  .duration = aArgs.Scalar(2),
                  .text = aArgs.Text()};
        break;
    case 55272:
        effect = {.op = ScreenOp::ResetHelp, .text = aArgs.Text()};
        break;
    case 55273:
    case 55274:
        effect = {.op = ScreenOp::Music, .release = aCallback == 55274, .form = aSelf};
        break;
    case 55454:
    case 55455: {
        const auto pov = aArgs.Number(8);
        const uint32_t camera = pov == 0 ? Control::scriptPov : pov == 1 ? Control::beastPov : 0;
        const uint32_t flags[] = {Control::move,  Control::fight,    camera,          Control::look, Control::sneak,
                                  Control::menus, Control::activate, Control::journal};
        effect = {.op = ScreenOp::Controls, .release = aCallback == 55455};
        for (uint32_t i = 0; i < std::size(flags); ++i)
            if (aArgs.Flag(i))
                effect.flags |= flags[i];
        break;
    }
    case 55456:
        effect = {.op = ScreenOp::Fade,
                  .release = !aArgs.Flag(0),
                  .flags = aArgs.Flag(1),
                  .strength = aArgs.Scalar(2),
                  .duration = aArgs.Scalar(3)};
        break;
    case 55488:
        effect = {.op = ScreenOp::Film, .text = aArgs.Text()};
        for (uint32_t i = 0; i < 4; ++i)
            if (aArgs.Flag(i + 1))
                effect.flags |= 1U << i;
        break;
    case 55494:
        effect = {.op = ScreenOp::Shake, .strength = aArgs.Scalar(1), .duration = aArgs.Scalar(2)};
        break;
    case 55495:
        effect = {.op = ScreenOp::Rumble,
                  .strength = aArgs.Scalar(0),
                  .second = aArgs.Scalar(1),
                  .duration = aArgs.Scalar(2)};
        break;
    case 55498:
        effect = {.op = ScreenOp::Cart, .release = !aArgs.Flag(0)};
        break;
    case 55564:
    case 55565:
        effect = {.op = ScreenOp::Perspective, .flags = aCallback == 55564};
        break;
    case 55575:
        if (auto camera = source.Follow(aView, aArgs.FirstForm()))
            inbox.Post(source, *camera);
        return ScreenPath::Posted;
    case 55577:
        effect = {.op = ScreenOp::Driven, .release = !aArgs.Flag(0)};
        break;
    case 55584:
        effect = {.op = ScreenOp::Blood, .flags = aArgs.Number(0)};
        break;
    case 55936:
        effect = {.op = ScreenOp::Image, .form = aSelf, .strength = aArgs.Scalar(0)};
        break;
    case 55937:
    case 55949:
        effect = {.op = ScreenOp::Blend, .release = aCallback == 55949, .form = aSelf, .duration = aArgs.Scalar(0)};
        break;
    case 55938: // PopTo stops the old form before triggering the replacement.
        inbox.Post(source, {.op = ScreenOp::Image, .release = true, .form = aSelf});
        effect = {.op = ScreenOp::Image, .form = aArgs.FirstForm(), .strength = aArgs.Scalar(1)};
        break;
    case 55939:
        effect = {.op = ScreenOp::Image, .release = true, .form = aSelf};
        break;
    default:
        return ScreenPath::Original;
    }
    inbox.Post(source, std::move(effect));
    return ScreenPath::Posted;
}

bool ScreenCapture::Box(const MessageText* apText, const IMessageBoxCallback* apCallback,
                        const MessageButtons* apButtons)
{
    if (!modal || !MessageBoxes::FromStack(apCallback, stack.number))
        return false;
    refused = true;
    if (!gate.CanAct() || !apText || !apButtons || !apButtons->data || apButtons->length > kScreenButtons ||
        apButtons->length > apButtons->capacity)
        return true;
    ScriptBox box{apText->text ? apText->text : ""};
    for (uint32_t i = 0; i < apButtons->length; ++i)
    {
        const char* text = (*apButtons)[i].text;
        box.buttons.push_back({text ? text : ""});
    }
    refused = !inbox.Ask(source, stack, std::move(box));
    return true;
}

bool ScreenCapture::Notice(const char* apText)
{
    if (modal)
        return false;
    if (gate.CanAct() && apText)
        inbox.Post(source, {.op = ScreenOp::Notice, .text = apText});
    return true;
}
} // namespace Coop::Native
