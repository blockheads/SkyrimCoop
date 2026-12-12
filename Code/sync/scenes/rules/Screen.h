#pragma once
#include <Values/Conversation.h>
#include <scenes/SceneTypes.h>

namespace Coop
{
enum class PlayerPart : uint8_t
{
    Original, // Non-player reference
    Local,
    Party,
    Guest,
    Ignore
};
[[nodiscard]] PlayerPart DecidePart(const ScriptView& aView, const ScriptCause& aCause, uint32_t aForm);
[[nodiscard]] bool StagesPlayer(ScreenOp aOp);

// No player denotes a story moment on every screen.
[[nodiscard]] PlayerId ScreenAudience(const ScriptCause& aCause, PlayerId aLocal);
[[nodiscard]] PlayerId EffectAudience(const ScriptCause& aCause, PlayerId aLocal, ScreenOp aOp);
[[nodiscard]] bool LocalRestriction(const ScriptCause& aCause, const ScreenEffect& aEffect);
[[nodiscard]] bool ValidScreenEffect(const ScreenEffect& aEffect);
[[nodiscard]] bool ValidBox(const ScriptBox& aBox);
[[nodiscard]] bool CanPresent(const ScriptCause& aCause, PlayerId aHost, std::span<const PlayerId> aPlayers);
[[nodiscard]] PlayerId BoxChooser(const ScriptCause& aCause, PlayerId aHost);
[[nodiscard]] bool Interrupted(const ScreenQuestion& aQuestion, const Conversation& aTalk, PlayerId aLocal);
[[nodiscard]] bool AcceptAnswer(const ScreenQuestion& aBox, PlayerId aSender, ScreenAnswer aAnswer);
[[nodiscard]] bool Lasting(ScreenOp aOp);
[[nodiscard]] ScreenLayers ChangeScreen(ScreenLayers aLayers, const ScreenChange& aChange);
[[nodiscard]] std::vector<ScreenEffect> ReleaseScreen(const ScreenLayers& aLayers);
[[nodiscard]] ScreenChange JoinScene(ScreenChange aActive);
[[nodiscard]] std::optional<ScreenEffect> ScreenStep(const ScreenLayers& aBefore, const ScreenLayers& aAfter,
                                                     const ScreenEffect& aCall);
} // namespace Coop
