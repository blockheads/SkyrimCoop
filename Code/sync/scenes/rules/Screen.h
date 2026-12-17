#pragma once
#include <Values/Conversation.h>
#include <scenes/SceneTypes.h>

namespace Coop
{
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
[[nodiscard]] std::optional<float> ImageElapsed(ImageTime aTime);
[[nodiscard]] ScreenLayers RefreshImages(ScreenLayers aLayers, const ScreenImages& aImages,
                                         std::optional<ActionId> aPresented);
[[nodiscard]] std::vector<uint32_t> CapturedImages(const ScreenImages& aImages);
[[nodiscard]] std::vector<uint32_t> ImagesToClear(std::span<const uint32_t> aCaptured, const ScreenImages& aImages,
                                                  const ScreenLayers& aShared, const ScreenLayers& aPersonal);
[[nodiscard]] bool Lasting(ScreenOp aOp);
[[nodiscard]] uint64_t ScreenOwner(const ScreenHolders& aHolders, PlayerId aPlayer, const SceneSource& aSource,
                                   const ScreenEffect& aEffect);
[[nodiscard]] ScreenLayers ChangeScreen(ScreenLayers aLayers, const ScreenChange& aChange);
[[nodiscard]] std::vector<ScreenEffect> ReleaseScreen(const ScreenLayers& aLayers);
[[nodiscard]] ScreenChange JoinScene(ScreenChange aActive);
[[nodiscard]] std::optional<ScreenEffect> ScreenStep(const ScreenLayers& aBefore, const ScreenLayers& aAfter,
                                                     const ScreenEffect& aCall, const ScreenImages& aImages);
} // namespace Coop
