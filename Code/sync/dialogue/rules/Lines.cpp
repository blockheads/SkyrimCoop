#include <algorithm>
#include <dialogue/rules/Lines.h>

namespace Coop
{
bool PluginLine(uint32_t aForm)
{
    return aForm != 0 && aForm < 0xFF000000;
}

bool CanHear(SpeechPart aPart, bool aProcess, bool aModel)
{
    // 37542 needs a live speaker. The subtitle manager can show a distant speaker's words.
    return aPart == SpeechPart::Subtitle || (aProcess && aModel);
}

bool ValidSpeech(const NpcSpeech& aSpeech)
{
    const auto& text = aSpeech.text;
    if (aSpeech.part == SpeechPart::Stop)
        return text.empty();
    if (text.empty() || text.size() > kDialogueText || text.contains('\0'))
        return false;
    if (aSpeech.part == SpeechPart::Subtitle)
        return true;
    if (aSpeech.part != SpeechPart::Voice || text.contains("..") || text.contains(':'))
        return false;
    constexpr std::string_view prefix = "data\\sound\\voice\\";
    return text.size() > prefix.size() &&
           std::ranges::equal(std::string_view(text).substr(0, prefix.size()), prefix, {}, [](char aChar) {
               return aChar == '/' ? '\\' : aChar >= 'A' && aChar <= 'Z' ? static_cast<char>(aChar + 32) : aChar;
           });
}

namespace
{
bool SameChoice(const DialogueLine& aFirst, const DialogueLine& aSecond)
{
    return aFirst.topic == aSecond.topic && aFirst.text == aSecond.text;
}
} // namespace

std::vector<JudgedRow> MergeLines(std::span<const Talker> aParty, std::span<const LineForPlayer> aLines)
{
    std::vector<JudgedRow> rows;
    for (const auto& [player, line] : aLines)
    {
        if (!PluginLine(line.topic) || !PluginLine(line.info) || (line.quest && !PluginLine(line.quest)) ||
            line.text.size() > kDialogueText || line.text.contains('\0') ||
            std::ranges::find(aParty, player, &Talker::player) == aParty.end())
            continue;
        auto row = std::ranges::find_if(rows, [&](const auto& aRow) { return SameChoice(aRow.display.line, line); });
        if (row == rows.end())
        {
            if (rows.size() == kDialogueRows)
                continue;
            rows.push_back({{line, {}}, {}});
            row = rows.end() - 1;
        }
        auto& eligible = row->display.eligible;
        if (std::ranges::find(eligible, player) == eligible.end())
        {
            eligible.push_back(player);
            row->lines.push_back(line);
        }
    }
    for (auto& [display, lines] : rows)
    {
        if (display.eligible.size() == aParty.size())
            continue;
        std::string suffix;
        for (const auto player : display.eligible)
        {
            const auto member = std::ranges::find(aParty, player, &Talker::player);
            suffix += (suffix.empty() ? " [" : ", ") + member->name;
        }
        if (display.line.text.size() + suffix.size() + 1 <= kDialogueText)
            display.line.text += suffix + "]";
    }
    return rows;
}

uint32_t KeepHighlight(const Conversation& aOld, std::span<const JudgedRow> aRows)
{
    if (aOld.highlight >= aOld.rows.size())
        return 0;
    const auto& old = aOld.rows[aOld.highlight].line;
    for (uint32_t i = 0; i < aRows.size(); ++i)
        if (SameChoice(aRows[i].display.line, old))
            return i;
    return 0;
}

bool SameDrawing(std::span<const DialogueRow> aOld, std::span<const DialogueRow> aNew)
{
    return std::ranges::equal(aOld, aNew, [](const auto& aLeft, const auto& aRight) {
        return SameChoice(aLeft.line, aRight.line) && aLeft.line.neverSaid == aRight.line.neverSaid;
    });
}

std::string PickedChat(std::string_view aText)
{
    constexpr size_t limit = kChatMaxLength;
    auto count = std::min(limit, aText.size());
    while (count && count < aText.size() && (static_cast<unsigned char>(aText[count]) & 0xC0) == 0x80)
        --count;
    return std::string(aText.substr(0, count));
}
} // namespace Coop
