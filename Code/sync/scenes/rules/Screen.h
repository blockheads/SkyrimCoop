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
[[nodiscard]] ScreenLayers ChangeScreen(ScreenLayers aLayers, const ScreenChange& aChange);
[[nodiscard]] std::vector<ScreenEffect> ReleaseScreen(const ScreenLayers& aLayers);
[[nodiscard]] ScreenChange JoinScene(ScreenChange aActive);
[[nodiscard]] std::optional<ScreenEffect> ScreenStep(const ScreenLayers& aBefore, const ScreenLayers& aAfter,
                                                     const ScreenEffect& aCall, const ScreenImages& aImages);

enum class ScreenStageRoute : uint8_t { Ordinary, Guests, Player, Skip };
struct ScreenDelivery
{
    PlayerId player{};
    std::optional<uint32_t> restriction;
    ScreenStageRoute stage{};
    ActorLife target;
    bool refresh{}, retain{};
};
struct SceneSnapshot
{
    ScreenLayers changes;
    std::vector<uint32_t> clear;
};
[[nodiscard]] ScreenDelivery DeliverScreen(const ScreenCall& aCall, PlayerId aHost, const ScreenChange* apRestriction);
[[nodiscard]] SceneSnapshot JoiningScene(const SceneHolders& aHolders, PlayerId aHost,
                                         std::span<const uint32_t> aCaptured,
                                           const ScreenImages& aImages);
[[nodiscard]] bool ShareQuestion(PlayerId aAudience);
[[nodiscard]] bool DropScreen(PlayerId aAudience, PlayerId aLeaving);
enum class PendingQuestion : uint8_t { Retain, Discard, Resume };
[[nodiscard]] PendingQuestion EndQuestion(PlayerId aAudience, std::optional<PlayerId> aLeaving, uint32_t aStack);
[[nodiscard]] bool GuestScreenCall(const ScreenCall& aCall, PlayerId aLocal);
[[nodiscard]] bool ReceiveScreen(const ScreenChange& aChange, ActionId aLast);
[[nodiscard]] bool ReceiveQuestion(const ScreenQuestion& aQuestion, ActionId aLast);
[[nodiscard]] bool PresentEffect(const ScreenEffect& aEffect, ActorLife aLocal);
enum class SceneExit : uint8_t { Replaced, Leave, Resume };
[[nodiscard]] SceneExit EndScene(bool aHost, bool aReplaced);
enum class PromptStep : uint8_t { Wait, Answered, Interrupt, Open, Poll, Reopen, Send };
struct PromptPlan
{
    PromptStep step{};
    bool close{};
    std::optional<ScreenEffect> notice;
};
[[nodiscard]] PromptPlan ShowPrompt(const ScreenPrompt& aPrompt, const Conversation& aTalk, PlayerId aLocal,
                                      bool aPort);
[[nodiscard]] bool ReadyPrompt(const ScreenPrompt& aPrompt, const Conversation& aTalk, PlayerId aLocal);
[[nodiscard]] PromptStep PollPrompt(const ScreenQuestion& aQuestion, PlayerId aLocal,
                                    std::optional<ScreenAnswer> aAnswer);

} // namespace Coop
