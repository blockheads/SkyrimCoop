#include "UiModels.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataTypeRegister.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>

namespace Ui
{
Rml::String PlayerColors::ForName(const Rml::String& aName)
{
    if (const auto it = m_colors.find(aName); it != m_colors.end())
        return it->second;

    constexpr std::array palette{"#64b5ff", "#65f08c", "#ffad4a", "#c78aff", "#ff79be", "#54e1ef",
                                "#ffe36b", "#ff7d75", "#b7eb49", "#8f9dff", "#f5a5ff", "#4ef0c8"};
    // Spread the first few players across contrasting hues before using similar shades.
    if (m_colors.size() < palette.size())
        return m_colors.emplace(aName, palette[m_colors.size()]).first->second;

    uint32_t hash = 2166136261u;
    for (const char cChar : aName)
        hash = (hash ^ static_cast<unsigned char>(cChar)) * 16777619u;
    const auto available = [&](const Rml::String& color) {
        return std::none_of(m_colors.begin(), m_colors.end(), [&](const auto& entry) { return entry.second == color; });
    };
    // Long sessions may encounter more names than the curated palette. Keep old colors stable and
    // generate additional light colors instead of reusing one already assigned to another name.
    for (uint32_t offset = 0;; ++offset)
    {
        const uint32_t rgb = hash + offset * 0x9e3779b9u;
        char color[8];
        std::snprintf(color, sizeof(color), "#%02x%02x%02x", 128u + ((rgb >> 14) & 127u), 128u + ((rgb >> 7) & 127u),
                      128u + (rgb & 127u));
        if (available(color))
            return m_colors.emplace(aName, color).first->second;
    }
}

Rml::String Member::Face()
{
    // The live HUD check mirrors these cutoffs in scripts/coop_harness/actions/session.py (_health_face).
    if (Health < 0.f)
        return "moods/neutral.png";
    if (Health <= 0.f)
        return "moods/dead.png";
    if (Health < 0.15f)
        return "moods/very-tired.png";
    if (Health < 0.30f)
        return "moods/tired.png";
    if (Health < 0.45f)
        return "moods/sad.png";
    if (Health < 0.60f)
        return "moods/neutral.png";
    if (Health < 0.75f)
        return "moods/happy.png";
    if (Health < 0.90f)
        return "moods/really-happy.png";
    return "moods/very-happy.png";
}

bool PartyModel::Bind(Rml::Context& aContext)
{
    auto model = aContext.CreateDataModel("party");
    if (!model)
        return false;
    auto member = model.RegisterStruct<Member>();
    if (!member || !member.RegisterMember("name", &Member::Name) || !member.RegisterMember("host", &Member::IsHost) ||
        !member.RegisterMember("face", &Member::Face) || !member.RegisterMember("level", &Member::Level) ||
        !member.RegisterMember("health", &Member::Health) || !member.RegisterMember("color", &Member::Color) ||
        !model.RegisterArray<Rml::Vector<Member>>() || !model.Bind("members", &Members) ||
        !model.Bind("visible", &Visible) || !model.Bind("opacity", &Opacity))
        return false;
    Handle = model.GetModelHandle();
    return true;
}

bool ChatModel::Bind(Rml::Context& aContext)
{
    auto model = aContext.CreateDataModel("chat");
    if (!model)
        return false;
    auto line = model.RegisterStruct<ChatLine>();
    if (!line || !line.RegisterMember("name", &ChatLine::Name) || !line.RegisterMember("text", &ChatLine::Text) ||
        !line.RegisterMember("system", &ChatLine::System) || !line.RegisterMember("color", &ChatLine::Color) ||
        !line.RegisterMember("perished", &ChatLine::Perished) ||
        !model.RegisterArray<Rml::Vector<ChatLine>>() || !model.Bind("lines", &Lines) || !model.Bind("open", &Open) ||
        !model.Bind("draft", &Draft))
        return false;
    Handle = model.GetModelHandle();
    return true;
}

bool DeathModel::Bind(Rml::Context& aContext)
{
    auto model = aContext.CreateDataModel("death");
    if (!model || !model.Bind("visible", &Visible) || !model.Bind("name", &Name) || !model.Bind("status", &Status) ||
        !model.Bind("leash_seconds", &LeashSeconds))
        return false;
    Handle = model.GetModelHandle();
    return true;
}

bool JoinModel::Bind(Rml::Context& aContext)
{
    auto model = aContext.CreateDataModel("join");
    if (!model)
        return false;
    if (auto row = model.RegisterStruct<CharacterRow>())
    {
        row.RegisterMember("number", &CharacterRow::Number);
        row.RegisterMember("name", &CharacterRow::Name);
        row.RegisterMember("source", &CharacterRow::Source);
    }
    if (!model.RegisterArray<Rml::Vector<CharacterRow>>() || !model.RegisterArray<Rml::Vector<Rml::String>>() || !model.Bind("visible", &Visible) ||
        !model.Bind("state", &State) || !model.Bind("step", &Step) || !model.Bind("completed", &Completed) ||
        !model.Bind("progress", &Progress) || !model.Bind("address", &Address) || !model.Bind("reason", &Reason) ||
        !model.Bind("message", &Message) || !model.Bind("details", &Details) || !model.Bind("characters", &Characters) ||
        !model.Bind("selected", &Selected))
        return false;
    Handle = model.GetModelHandle();
    return true;
}

Rml::Vector<ChatLine> ShownChatLines(const Rml::Vector<ReceivedLine>& acReceived, bool aOpen,
                                     std::chrono::steady_clock::time_point aNow)
{
    constexpr auto cShownFor = std::chrono::seconds(10);
    const size_t cCount = aOpen ? cChatLinesOpen : 6;
    Rml::Vector<ChatLine> shown;
    for (size_t i = acReceived.size() > cCount ? acReceived.size() - cCount : 0; i < acReceived.size(); ++i)
        if (aOpen || aNow - acReceived[i].At < cShownFor)
            shown.push_back(acReceived[i].Line);
    return shown;
}

void JoinModel::Move(int aMoves)
{
    if (Characters.empty())
        return;
    Selected = std::clamp(Selected + aMoves, 0, int(Characters.size()) - 1);
    Handle.DirtyVariable("selected");
}

Rml::String JoinModel::Highlighted() const
{
    return "pick-" + std::to_string(Selected);
}

Rml::String JoinModel::CopyText() const
{
    Rml::String text = "state " + State + "\nreason " + Reason + "\nmessage " + Message;
    for (const auto& cDetail : Details)
        text += "\ndetail " + cDetail;
    return text;
}
} // namespace Ui
