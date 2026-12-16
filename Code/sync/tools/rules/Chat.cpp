#include <algorithm>
#include <charconv>
#include <memory>
#include <time/TimeTypes.h>
#include <tools/rules/Chat.h>
#include <tools/rules/Developer.h>
#include <tools/rules/Difficulty.h>
#include <tools/rules/Text.h>
#include <utility>

namespace Coop
{
namespace
{
std::string_view Trim(std::string_view aText)
{
    const auto first = aText.find_first_not_of(' ');
    if (first == std::string_view::npos)
        return {};
    return aText.substr(first, aText.find_last_not_of(' ') - first + 1);
}

std::string_view TakeWord(std::string_view& aText)
{
    const auto word = aText.substr(0, aText.find(' '));
    aText = Trim(aText.substr(word.size()));
    return word;
}

bool ReadNumber(std::string_view aWord, uint32_t& aValue)
{
    if (aWord.empty())
        return false;
    const auto* end = std::to_address(aWord.end());
    const auto result = std::from_chars(std::to_address(aWord.begin()), end, aValue);
    return result.ec == std::errc{} && result.ptr == end;
}

// Decode one scalar so a broken sequence or a Unicode line separator cannot start a new speaker.
size_t ReadCharacter(std::string_view aText, uint32_t& aCode)
{
    const auto lead = static_cast<uint8_t>(aText.front());
    if (lead < 0x80)
    {
        aCode = lead;
        return 1;
    }
    if (lead < 0xc2 || lead > 0xf4)
        return 0;
    const size_t count = lead < 0xe0 ? 2u : lead < 0xf0 ? 3u : 4u;
    if (count > aText.size())
        return 0;
    aCode = lead & (0x7fu >> count);
    for (size_t i = 1; i < count; ++i)
    {
        const auto next = static_cast<uint8_t>(aText[i]);
        if ((next & 0xc0) != 0x80)
            return 0;
        aCode = (aCode << 6) | (next & 0x3fu);
    }
    if ((count == 3 && aCode < 0x800) || (count == 4 && aCode < 0x10000) || (aCode >= 0xd800 && aCode <= 0xdfff) ||
        aCode > 0x10ffff)
        return 0;
    return count;
}
} // namespace

std::string ChatText(std::string_view aText)
{
    aText = aText.substr(0, kChatMaxLength);
    std::string clean;
    clean.reserve(aText.size());
    while (!aText.empty())
    {
        uint32_t code{};
        const auto size = ReadCharacter(aText, code);
        if (!size)
            break;
        if (code >= 0x20 && (code < 0x7f || code > 0x9f) && (code < 0x2028 || code > 0x202e) &&
            (code < 0x2066 || code > 0x2069))
            clean.append(aText.substr(0, size));
        aText.remove_prefix(size);
    }
    return clean;
}

std::string PartyName(std::string_view aName, PlayerId aPlayer, std::string_view aPrevious)
{
    auto name = ChatText(aName);
    const auto label = Trim(name);
    if (label.empty() || SameChatWord(Trim(label.substr(0, label.find(':'))), "OnlineHost"))
        return aPrevious.empty() ? "Player " + std::to_string(static_cast<uint32_t>(aPlayer)) : std::string(aPrevious);
    return name;
}

ChatCommand ParseCommand(std::string_view aText)
{
    const auto clean = ChatText(aText);
    if (Trim(clean).empty())
        return {};
    if (!clean.starts_with('/'))
        return {ChatAction::Say, clean};
    if (clean != aText)
        return {ChatAction::Notify, "Enter the command on one line within the chat limit."};

    auto args = Trim(aText.substr(1));
    auto verb = TakeWord(args);
    if (SameChatWord(verb, "steam"))
    {
        if (args.empty())
            return {ChatAction::Steam};
        verb = TakeWord(args);
        if (!SameChatWord(verb, "invite") && !SameChatWord(verb, "leave"))
            return {ChatAction::Notify, "Use /steam, /steam invite <Steam name> or /steam leave."};
    }
    if (SameChatWord(verb, "invite"))
    {
        if (args.empty())
            return {ChatAction::Notify, "Use /invite followed by your friend's full Steam name."};
        return {ChatAction::Invite, std::string(args)};
    }
    if (SameChatWord(verb, "leave"))
    {
        if (!args.empty())
            return {ChatAction::Notify, "Use /leave without a name."};
        return {ChatAction::Leave};
    }
    if (SameChatWord(verb, "bug"))
    {
        if (args.empty())
            return {ChatAction::Notify, "Use /bug followed by a description."};
        return {ChatAction::Report, std::string(args)};
    }
    if (SameChatWord(verb, "export"))
        return args.empty() ? ChatCommand{ChatAction::Export} : ChatCommand{ChatAction::Notify, "Use /export."};
    if (SameChatWord(verb, "perf"))
        return args.empty() ? ChatCommand{ChatAction::Performance} : ChatCommand{ChatAction::Notify, "Use /perf."};
    if (SameChatWord(verb, "settime"))
    {
        uint32_t hours{}, minutes{};
        if (ReadNumber(TakeWord(args), hours) && hours < 24 && ReadNumber(args, minutes) && minutes < 60)
            return {.action = ChatAction::SetTime, .minutes = hours * 60 + minutes};
        return {ChatAction::Notify, "Use /settime <hours 0-23> <minutes 0-59>."};
    }
    if (SameChatWord(verb, "weather"))
    {
        for (const auto& preset : kWeatherPresets)
            if (SameChatWord(args, preset.name))
                return {.action = ChatAction::SetWeather, .weather = preset.form};
        return {ChatAction::Notify, "Use /weather with clear, rain, snow, storm, blizzard or fog."};
    }
    if (SameChatWord(verb, "tpa") || SameChatWord(verb, "teleportall"))
    {
        if (!args.empty())
            return {ChatAction::Notify, "Use /tpa to bring everyone to you."};
        return {ChatAction::Gather};
    }
    if (SameChatWord(verb, "leash"))
    {
        if (args.empty())
            return {ChatAction::Leash};
        if (SameChatWord(args, "on") || SameChatWord(args, "off"))
            return {.action = ChatAction::Leash, .leash = SameChatWord(args, "on")};
        return {ChatAction::Notify, "Use /leash, /leash on or /leash off."};
    }
    if (SameChatWord(verb, "difficulty"))
    {
        if (args.empty())
            return {ChatAction::ShowDifficulty};
        if (const auto choice = DifficultyNumber(args))
            return {ChatAction::SetDifficulty, {}, *choice};
        return {ChatAction::Notify, "Use /difficulty with Novice, Apprentice, Adept, Expert, Master or Legendary."};
    }
    if (Dev::IsDevCommand(clean))
    {
        auto parsed = Dev::Parse(clean);
        if (!parsed.run)
            return {ChatAction::Notify, std::move(parsed.error)};
        return {ChatAction::Developer, clean};
    }
    return {
        ChatAction::Notify,
        "Use /invite <Steam name>, /leave, /steam, /difficulty [name], /settime, /weather, /tpa, /leash [on|off] or /dev."};
}

ChatCommand DecideCommand(std::string_view aText, bool aPlaying, bool aHost, std::optional<uint32_t> aDifficulty,
                          bool aChatOnly)
{
    auto command = ParseCommand(aText);
    if (command.action == ChatAction::Report && !aPlaying)
        return {ChatAction::Notify, "Join the world before reporting a party problem."};
    if (aChatOnly)
    {
        switch (command.action)
        {
        case ChatAction::Developer:
        case ChatAction::Gather:
        case ChatAction::Leash:
        case ChatAction::SetTime:
        case ChatAction::SetWeather:
        case ChatAction::SetDifficulty:
            return {ChatAction::Notify, "Wait until you are back in play to use that command."};
        default:
            return command;
        }
    }
    if (!aPlaying && command.action == ChatAction::Developer)
        return {ChatAction::Notify, "Join a party before using a developer command."};
    if (!aPlaying && (command.action == ChatAction::Gather || command.action == ChatAction::Leash))
        return {ChatAction::Notify, "Join a party before using a travel command."};
    if (command.action == ChatAction::ShowDifficulty)
        return {ChatAction::Notify, aDifficulty ? "Difficulty is " + std::string(DifficultyName(*aDifficulty)) + "."
                                                : "Waiting for the host's difficulty."};
    if (command.action == ChatAction::SetDifficulty && !aHost)
        return {ChatAction::Notify, std::string(kHostDifficultyOnly)};
    if (!aPlaying && (command.action == ChatAction::Say || command.action == ChatAction::SetDifficulty ||
                      command.action == ChatAction::SetTime || command.action == ChatAction::SetWeather))
        return {ChatAction::Notify, "Wait until you have joined before sending chat."};
    return command;
}

bool ValidReport(std::string_view aText)
{
    return !Trim(aText).empty() && aText == ChatText(aText);
}

std::optional<PartySpeech> DecideSpeech(PlayerId aSender, bool aMember, std::string_view aText)
{
    if (!aMember || aSender == PlayerId{})
        return {};
    auto text = ChatText(aText);
    if (Trim(text).empty() || text.starts_with('/'))
        return {};
    return PartySpeech{aSender, std::move(text)};
}

ChatLine SystemLine(std::string_view aText)
{
    return {{}, {}, ChatText(aText), true};
}

bool AnnounceGift(GrantCause aCause, ItemId aItem, std::span<const Holding> aCredits)
{
    // A found key was already announced at the take, before topping up the other bags.
    return aCause == GrantCause::Story && aItem != ItemId{} && aItem != kGold &&
           std::ranges::any_of(aCredits, [](const Holding& aCredit) { return aCredit.count > 0; });
}

std::string DescribePartyItem(const StackKey& aItem, std::string_view aFormName, const PartyProfile* apFinder)
{
    std::string_view custom = aItem.name;
    if (aItem.HasBinding() && custom.starts_with(kPartyMark))
        custom.remove_prefix(kPartyMark.size());
    auto name = ChatText(custom);
    if (Trim(name).empty())
        name = ChatText(aFormName);
    if (Trim(name).empty())
        name = "item " + std::to_string(static_cast<uint64_t>(aItem.base));
    return ChatText(apFinder ? apFinder->name + " found " + name + " for the party" : "The party received " + name);
}

std::optional<ChatLine> DescribeSpeech(const PartySpeech& aSpeech, const PartyProfile* apSpeaker)
{
    if (aSpeech.speaker == PlayerId{})
        return SystemLine(aSpeech.text);
    if (!apSpeaker)
        return {};
    const auto line = DecideSpeech(aSpeech.speaker, true, aSpeech.text);
    if (!line)
        return {};
    return ChatLine{aSpeech.speaker, apSpeaker->name, line->text};
}

ChatLine DescribeDeath(const PartyProfile& aVictim, const PartyProfile* apKiller)
{
    const auto text = apKiller && apKiller->body != aVictim.body
                          ? aVictim.name + " was killed by " + apKiller->name + "."
                          : aVictim.name + " has perished.";
    return {{}, {}, text, true, true};
}
} // namespace Coop
