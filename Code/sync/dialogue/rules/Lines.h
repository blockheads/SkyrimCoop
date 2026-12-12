#pragma once
#include <dialogue/DialogueTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] bool PluginLine(uint32_t aForm);
[[nodiscard]] bool ValidSpeech(const NpcSpeech& aSpeech);
[[nodiscard]] bool CanHear(SpeechPart aPart, bool aProcess, bool aModel);
[[nodiscard]] std::vector<JudgedRow> MergeLines(std::span<const Talker> aParty, std::span<const LineForPlayer> aLines);
[[nodiscard]] uint32_t KeepHighlight(const Conversation& aOld, std::span<const JudgedRow> aRows);
[[nodiscard]] bool SameDrawing(std::span<const DialogueRow> aOld, std::span<const DialogueRow> aNew);
[[nodiscard]] std::string PickedChat(std::string_view aText);
} // namespace Coop
