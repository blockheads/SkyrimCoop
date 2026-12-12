#include <algorithm>
#include <cmath>
#include <scenes/rules/Screen.h>

namespace Coop
{
PlayerId ScreenAudience(const ScriptCause& aCause, PlayerId aLocal)
{
    if (aCause.setup)
        return aLocal;
    if ((aCause.story || aCause.line.info) && !aCause.personal)
        return {};
    if (aCause.line.player != PlayerId{})
        return aCause.line.player;
    return aCause.personal ? aLocal : PlayerId{};
}

bool SceneSource::RelayBox(const ScriptView& aView) const
{
    // A local private box can keep its original Skyrim callback. Only the world VM has a stack to relay.
    return aView.local == aView.host && ScreenAudience(cause, aView.local) != aView.local;
}

std::optional<ScreenEffect> SceneSource::Follow(const ScriptView& aView, uint32_t aForm) const
{
    // SetCameraTarget(Game.GetPlayer()) gives the view back to each participating character.
    if (!aForm || aForm == 0x14)
        return ScreenEffect{.op = ScreenOp::Camera, .release = true};
    for (const auto& member : aView.party)
        if (member.copy && member.copy->form == aForm)
            return ScreenEffect{
                .op = ScreenOp::Camera, .release = member.player == cause.line.player, .target = member.body};
    if (const auto it = aView.targets.find(aForm); it != aView.targets.end())
        return ScreenEffect{.op = ScreenOp::Camera, .target = it->second};
    return {};
}

namespace
{
bool Text(std::string_view aText, size_t aMax)
{
    return aText.size() <= aMax && !aText.contains('\0');
}

// A failed conditional button is a single space in 55255. Keep its position but never accept it.
bool Offered(const ScreenButton& aRow)
{
    return !aRow.label.empty() && aRow.label != " ";
}

bool Movie(std::string_view aText)
{
    if (aText.empty() || aText.size() > 240 || aText.contains("..") ||
        aText.find_first_of(":/\\") != std::string_view::npos)
        return false;
    // Skyrim also accepts a bare name.
    const auto dot = aText.find('.');
    return dot == std::string_view::npos || aText.substr(dot) == ".bik" || aText.substr(dot) == ".bk2";
}

bool SameResource(const ScreenEffect& aLeft, const ScreenEffect& aRight)
{
    return aLeft.op == aRight.op &&
           ((aLeft.op != ScreenOp::Music && aLeft.op != ScreenOp::Image) || aLeft.form == aRight.form);
}

std::optional<ScreenEffect> Current(const ScreenLayers& aLayers, const ScreenEffect& aCall)
{
    std::optional<ScreenEffect> result;
    for (const auto& layer : aLayers)
        if (SameResource(layer.effect, aCall))
        {
            if (result && aCall.op == ScreenOp::Controls)
                result->flags |= layer.effect.flags;
            else
                result = layer.effect;
        }
    return result;
}
} // namespace

bool ValidScreenEffect(const ScreenEffect& aEffect)
{
    if (!Text(aEffect.text, kScreenText) || !std::isfinite(aEffect.strength) || !std::isfinite(aEffect.second) ||
        !std::isfinite(aEffect.duration) || aEffect.form >= 0xff000000)
        return false;
    switch (aEffect.op)
    {
    case ScreenOp::Controls:
        return aEffect.flags && !(aEffect.flags & ~Control::all);
    case ScreenOp::Camera:
        return aEffect.release || (aEffect.target.actor != SubjectId{} && aEffect.target.life != LifeId{});
    case ScreenOp::Perspective:
    case ScreenOp::Fade:
        return aEffect.flags <= 1;
    case ScreenOp::Driven:
    case ScreenOp::Cart:
        return true;
    case ScreenOp::Image:
    case ScreenOp::Music:
    case ScreenOp::Help:
        return aEffect.form != 0;
    case ScreenOp::Blend:
        return aEffect.release || aEffect.form != 0;
    case ScreenOp::Film:
        return Movie(aEffect.text) && aEffect.flags <= 15;
    case ScreenOp::Blood:
        return aEffect.flags <= 255;
    case ScreenOp::Shake:
    case ScreenOp::Rumble:
        return aEffect.duration >= 0;
    case ScreenOp::Notice:
    case ScreenOp::ResetHelp:
        return !aEffect.text.empty();
    }
    return false;
}

bool ValidBox(const ScriptBox& aBox)
{
    return Text(aBox.text, kScreenText) && aBox.buttons.size() <= kScreenButtons &&
           std::ranges::all_of(aBox.buttons, [](const auto& row) { return Text(row.label, kButtonText); }) &&
           std::ranges::any_of(aBox.buttons, Offered);
}

bool CanPresent(const ScriptCause& aCause, PlayerId aHost, std::span<const PlayerId> aPlayers)
{
    if (aCause.departed && !aCause.story && !aCause.line.info)
        return false;
    const auto player = ScreenAudience(aCause, aHost);
    return player == PlayerId{} || std::ranges::find(aPlayers, player) != aPlayers.end();
}

PlayerId BoxChooser(const ScriptCause& aCause, PlayerId aHost)
{
    const auto player = ScreenAudience(aCause, aHost);
    return player == PlayerId{} ? aHost : player;
}

bool AcceptAnswer(const ScreenQuestion& aBox, PlayerId aSender, ScreenAnswer aAnswer)
{
    return aBox.id == aAnswer.id && aBox.chooser == aSender && aAnswer.button < aBox.box.buttons.size() &&
           Offered(aBox.box.buttons[aAnswer.button]);
}

bool Lasting(ScreenOp aOp)
{
    return aOp <= ScreenOp::Blend;
}

ScreenLayers ChangeScreen(ScreenLayers aLayers, const ScreenChange& aChange)
{
    if (!Lasting(aChange.effect.op))
        return aLayers;
    auto next = aChange;
    const auto held = std::ranges::find_if(aLayers, [&](const auto& old) {
        // A local script on the guest has no network id. Its owner can never release a host's hold.
        return (old.id == ActionId{}) == (aChange.id == ActionId{}) && old.holder == aChange.holder &&
               SameResource(old.effect, aChange.effect);
    });
    if (held != aLayers.end())
    {
        if (next.effect.op == ScreenOp::Controls)
        {
            if (next.effect.release)
            {
                held->effect.flags &= ~next.effect.flags;
                if (held->effect.flags)
                    return aLayers;
            }
            else
                next.effect.flags |= held->effect.flags;
        }
        aLayers.erase(held);
    }
    if (!next.effect.release)
        aLayers.push_back(std::move(next));
    return aLayers;
}

ScreenChange JoinScene(ScreenChange aActive)
{
    if (aActive.effect.op == ScreenOp::Fade)
        aActive.effect.strength = aActive.effect.duration = 0; // Already black or white.
    if (aActive.effect.op == ScreenOp::Blend)
        aActive.effect.duration = 0;
    return aActive;
}

std::optional<ScreenEffect> ScreenStep(const ScreenLayers& aBefore, const ScreenLayers& aAfter,
                                       const ScreenEffect& aCall)
{
    if (!Lasting(aCall.op))
        return aCall;
    const auto old = Current(aBefore, aCall);
    const auto next = Current(aAfter, aCall);
    if (next == old)
        return {};
    if (aCall.op == ScreenOp::Controls)
    {
        auto step = aCall;
        step.flags = old.value_or(ScreenEffect{}).flags ^ next.value_or(ScreenEffect{}).flags;
        return step;
    }
    if (next)
        return next;
    auto stop = aCall;
    stop.release = true;
    return stop;
}
} // namespace Coop
