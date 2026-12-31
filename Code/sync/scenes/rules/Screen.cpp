#include <algorithm>
#include <cmath>
#include <core/ReferenceTypes.h>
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

PlayerPart SceneSource::Part(const ScriptView& aView, uint32_t aForm, bool aMove) const
{
    if (!aForm || (aForm != kPlayerRef && std::ranges::none_of(aView.party, [aForm](const ScriptMember& member) {
                       return member.copy && member.copy->form == aForm;
                   })))
        return PlayerPart::Original;
    if (cause.world != aView.world || (cause.departed && !cause.story && !cause.line.info))
        return PlayerPart::Ignore;
    const auto audience = ScreenAudience(cause, aView.local);
    if (audience == aView.local)
        return PlayerPart::Local;
    if (aView.local != aView.host)
        return PlayerPart::Ignore;
    if (audience == PlayerId{})
        return PlayerPart::Party;
    const auto* member = aView.Member(audience);
    return member && member->body == cause.line.character && (aMove || !member->travelling)
               ? PlayerPart::Guest
               : PlayerPart::Ignore;
}

bool StagesPlayer(ScreenOp aOp)
{
    return aOp == ScreenOp::Idle || aOp == ScreenOp::Animation;
}

PlayerId EffectAudience(const ScriptCause& aCause, PlayerId aLocal, ScreenOp aOp)
{
    if (StagesPlayer(aOp))
        return ScreenAudience(aCause, aLocal);
    // A wall can still be watching the whole party after the first entrant set its timer.
    if (aCause.timer && !aCause.personal && !aCause.setup && aOp != ScreenOp::Controls && aOp != ScreenOp::Driven)
        return {};
    return ScreenAudience(aCause, aLocal);
}

bool LocalRestriction(const ScriptCause& aCause, const ScreenEffect& aEffect)
{
    // A restriction alone (e.g. fighting disabled) doesn't start a cutscene.
    constexpr uint32_t restrictions = Control::fight | Control::sneak | Control::menus;
    return aEffect.op == ScreenOp::Controls && !aEffect.release && !(aEffect.flags & ~restrictions) && !aCause.story &&
           !aCause.line.info && !aCause.personal && !aCause.setup && aCause.line.player == PlayerId{};
}

MessageRoute SceneSource::Message(const ScriptView& aView) const
{
    if (cause.world != aView.world || (cause.departed && !cause.story && !cause.line.info))
        return MessageRoute::Ignore;
    if (ScreenAudience(cause, aView.local) == aView.local)
        return MessageRoute::Local;
    if (aView.local == aView.host)
        return MessageRoute::Relay;
    // The host already presents the story. A direct guest query can only address its own screen.
    if (cause.untracked || cause.story || cause.line.info || cause.line.quest || cause.line.player != PlayerId{})
        return MessageRoute::Ignore;
    return MessageRoute::Local;
}

std::optional<ScreenEffect> SceneSource::Follow(const ScriptView& aView, uint32_t aForm) const
{
    // SetCameraTarget(Game.GetPlayer()) gives the view back to each participating character.
    if (!aForm || aForm == kPlayerRef)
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

bool SameHolder(const ScreenChange& aOld, const ScreenChange& aChange)
{
    // Local guest calls have no network id. They cannot release a host hold with the same numeric owner.
    return (aOld.id == ActionId{}) == (aChange.id == ActionId{}) && aOld.holder == aChange.holder;
}

bool DirectsCamera(const ScreenEffect& aEffect)
{
    return aEffect.op == ScreenOp::Camera || aEffect.op == ScreenOp::Driven ||
           (aEffect.op == ScreenOp::Controls &&
            (aEffect.flags & (Control::move | Control::scriptPov | Control::beastPov)));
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
    // A playback offset positions a newly joined image once. It doesn't change the hold.
    if (result)
        result->resume.reset();
    return result;
}
} // namespace

bool ValidScreenEffect(const ScreenEffect& aEffect)
{
    if (aEffect.resume && (aEffect.op != ScreenOp::Image || aEffect.release || !std::isfinite(*aEffect.resume) ||
                           *aEffect.resume < 0))
        return false;
    if (!Text(aEffect.text, kScreenText) || !std::isfinite(aEffect.strength) || !std::isfinite(aEffect.second) ||
        !std::isfinite(aEffect.duration) || aEffect.form >= 0xff000000)
        return false;
    switch (aEffect.op)
    {
    case ScreenOp::SavedControls:
        return !aEffect.release && aEffect.flags && !(aEffect.flags & ~Control::map);
    case ScreenOp::Controls:
        return aEffect.flags && !(aEffect.flags & ~Control::all);
    case ScreenOp::Camera:
        return aEffect.release || (aEffect.target.actor != SubjectId{} && aEffect.target.life != LifeId{});
    case ScreenOp::Perspective:
    case ScreenOp::Fade:
        return aEffect.flags <= 1;
    case ScreenOp::Driven:
        return !aEffect.form; // Only the observed host player can supply a scene package.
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
    case ScreenOp::Idle:
        return aEffect.form && !aEffect.release;
    case ScreenOp::Animation:
        return !aEffect.release && !aEffect.text.empty() && aEffect.text.size() <= 256;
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

bool Interrupted(const ScreenQuestion& aQuestion, const Conversation& aTalk, PlayerId aLocal)
{
    // Both ids come from the host's action sequence. The greeting can ask a new question itself.
    return aTalk.forced && aQuestion.id < aTalk.turn.conversation &&
           std::ranges::find(aTalk.participants, aLocal) != aTalk.participants.end();
}

bool AcceptAnswer(const ScreenQuestion& aBox, PlayerId aSender, ScreenAnswer aAnswer)
{
    return aBox.id == aAnswer.id && aBox.chooser == aSender && aAnswer.button < aBox.box.buttons.size() &&
           Offered(aBox.box.buttons[aAnswer.button]);
}

std::optional<float> ImageElapsed(ImageTime aTime)
{
    if (!aTime.duration)
        return 0.f;
    if (!std::isfinite(aTime.elapsed) || !std::isfinite(*aTime.duration) || aTime.elapsed > *aTime.duration)
        return {};
    return std::max(aTime.elapsed, 0.f);
}

namespace
{
std::optional<float> PlayingImage(const ScreenImages& aImages, uint32_t aForm)
{
    const auto it = aImages.find(aForm);
    return it != aImages.end() ? ImageElapsed(it->second) : std::nullopt;
}
} // namespace

ScreenLayers RefreshImages(ScreenLayers aLayers, const ScreenImages& aImages, std::optional<ActionId> aPresented)
{
    // A new Apply can still be waiting for its first host frame.
    for (auto it = aLayers.begin(); it != aLayers.end();)
    {
        if (it->effect.op == ScreenOp::Image && (!aPresented || it->id <= *aPresented))
        {
            it->effect.resume = PlayingImage(aImages, it->effect.form);
            if (!it->effect.resume)
            {
                it = aLayers.erase(it);
                continue;
            }
        }
        ++it;
    }
    return aLayers;
}

std::vector<uint32_t> CapturedImages(const ScreenImages& aImages)
{
    std::vector<uint32_t> forms;
    for (const auto& [form, time] : aImages)
        if (!time.excluded && IsFileForm(form))
            forms.push_back(form);
    return forms;
}

std::vector<uint32_t> ImagesToClear(std::span<const uint32_t> aCaptured, const ScreenImages& aImages,
                                    const ScreenLayers& aShared, const ScreenLayers& aPersonal)
{
    std::vector<uint32_t> clear;
    for (const auto form : aCaptured)
    {
        const ScreenEffect image{.op = ScreenOp::Image, .form = form};
        if (!Current(aShared, image) && (Current(aPersonal, image) || !PlayingImage(aImages, form)))
            clear.push_back(form);
    }
    return clear;
}

bool Lasting(ScreenOp aOp)
{
    return aOp <= ScreenOp::Blend;
}

uint64_t ScreenOwner(const ScreenHolders& aHolders, PlayerId aPlayer, const SceneSource& aSource,
                     const ScreenEffect& aEffect)
{
    if (!aSource.direct || aEffect.op != ScreenOp::Image || !aEffect.release)
        return aSource.owner;

    // 18573 stops the first instance by form. A direct Remove has no script holder of its own.
    auto owner = aSource.owner;
    std::optional<ActionId> first;
    for (const auto& [key, layers] : aHolders)
    {
        if (key.first != aPlayer)
            continue;
        for (const auto& layer : layers)
            if (SameResource(layer.effect, aEffect) && (!first || layer.id < *first))
            {
                first = layer.id;
                owner = key.second;
            }
    }
    return owner;
}

ScreenLayers ChangeScreen(ScreenLayers aLayers, const ScreenChange& aChange)
{
    if (!Lasting(aChange.effect.op))
        return aLayers;
    auto next = aChange;
    const auto held = std::ranges::find_if(
        aLayers, [&](const auto& old) { return SameHolder(old, aChange) && SameResource(old.effect, aChange.effect); });
    if (next.effect.release)
    {
        if (held == aLayers.end())
            return aLayers;
        const bool directing = DirectsCamera(held->effect);
        if (next.effect.op == ScreenOp::Controls)
            held->effect.flags &= ~next.effect.flags;
        if (next.effect.op != ScreenOp::Controls || !held->effect.flags)
            aLayers.erase(held);
        // ForceFirst/ThirdPerson has no matching off switch. The last camera hold ends its perspective.
        if (directing && std::ranges::none_of(aLayers, [&](const auto& layer) {
                return SameHolder(layer, aChange) && DirectsCamera(layer.effect);
            }))
            std::erase_if(aLayers, [&](const auto& layer) {
                return SameHolder(layer, aChange) && layer.effect.op == ScreenOp::Perspective;
            });
        return aLayers;
    }
    if (held != aLayers.end())
    {
        if (next.effect.op == ScreenOp::Controls)
            next.effect.flags |= held->effect.flags;
        aLayers.erase(held);
    }
    aLayers.push_back(std::move(next));
    return aLayers;
}

std::vector<ScreenEffect> ReleaseScreen(const ScreenLayers& aLayers)
{
    std::vector<ScreenEffect> stops;
    for (const auto& layer : aLayers)
    {
        if (layer.effect.op == ScreenOp::Camera)
            continue; // The current registration must also match.
        const auto held =
            std::ranges::find_if(stops, [&](const auto& stop) { return SameResource(stop, layer.effect); });
        if (held != stops.end())
        {
            if (held->op == ScreenOp::Controls)
                held->flags |= layer.effect.flags;
            continue;
        }
        auto& stop = stops.emplace_back(layer.effect);
        stop.release = true;
        stop.duration = stop.strength = 0;
        stop.resume.reset();
    }
    return stops;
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
                                       const ScreenEffect& aCall, const ScreenImages& aImages)
{
    if (!Lasting(aCall.op))
        return aCall;
    const auto old = Current(aBefore, aCall);
    auto next = Current(aAfter, aCall);
    if (next == old)
    {
        // Skyrim can restore an image before either game has seen its Apply.
        if (!old && aCall.op == ScreenOp::Image && aCall.release && PlayingImage(aImages, aCall.form))
            return aCall;
        // A timed modifier can end without Remove (MQKillDragonScript). ChangeScreen appends the latest Apply.
        if (aCall.op == ScreenOp::Image && !aCall.release && !aAfter.empty())
        {
            const auto& applied = aAfter.back();
            if (std::ranges::any_of(aBefore, [&](const auto& layer) {
                    return layer.id < applied.id && SameHolder(layer, applied) && SameResource(layer.effect, aCall);
                }))
                return aCall;
        }
        return {};
    }
    if (aCall.op == ScreenOp::Controls)
    {
        auto step = aCall;
        step.flags = old.value_or(ScreenEffect{}).flags ^ next.value_or(ScreenEffect{}).flags;
        return step;
    }
    if (next)
        return aCall.op == ScreenOp::Image && !aCall.release ? aCall : *next;
    auto stop = aCall;
    stop.release = true;
    return stop;
}
} // namespace Coop
