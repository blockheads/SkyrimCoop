#include <Interface/CompassFrames.h>
#include <Interface/IMenu.h>
#include <Interface/UI.h>
#include <VersionDb.h>
#include <adapters/Maps/Map.h>
#include <adapters/Maps/Movie.h>
#include <cmath>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
namespace
{
constexpr auto kArray = "_root.HUDMovieBaseInstance.CompassTargetDataA";

GFxMovie* Hud()
{
    auto* ui = UI::Get();
    auto* menu = ui ? ui->FindMenuByName("HUD Menu") : nullptr;
    return menu ? menu->uiMovie : nullptr;
}
} // namespace

void Map::CompassFailed(const char* apPart)
{
    if (!m_failedHud.exchange(true))
    {
        ++m_hudFailures;
        spdlog::warn("Party compass unavailable until HUD reopens (check hudmenu.swf, {})", apPart);
    }
}

// 51668 has resized the native array and finished filling all four values per marker.
void Map::BeforeCompass()
{
    m_appended = {};
    const auto view = m_view.Read();
    if (!view || view->members.empty() || m_failedHud)
        return;
    POINTER_SKYRIMSE(CompassFrames, frames, 406118);
    if (!frames.Get() || !frames->player)
        return CompassFailed("player frame");
    m_values.clear();
    for (const auto& [player, marker] : view->members)
    {
        if (!marker.bearing)
            continue;
        m_values.push_back(Movie::Number(static_cast<double>(*marker.bearing)));
        m_values.push_back(Movie::Number(100));
        m_values.push_back(Movie::Number(frames->player));
        m_values.push_back(Movie::Number(100));
    }
    if (m_values.empty())
        return;
    auto* hud = Hud();
    if (!hud)
        return CompassFailed("HUD movie");
    const auto length = Movie::Read(*hud, "_root.HUDMovieBaseInstance.CompassTargetDataA.length");
    if (!length || !(*length >= 0 && *length <= 65536) || std::fmod(*length, 4.0) != 0)
        return CompassFailed("CompassTargetDataA.length");
    const auto start = static_cast<uint32_t>(*length);
    if (!hud->SetVariableArray(5, kArray, start, m_values.data(), static_cast<uint32_t>(m_values.size()), 0))
        return CompassFailed("CompassTargetDataA");
    m_appended = {start / 4, static_cast<uint32_t>(m_values.size() / 4)};
}

void Map::AfterCompass(bool aDrew)
{
    if (m_appended.count && !aDrew)
        CompassFailed("SetCompassMarkers");
    const auto shown = aDrew ? m_appended : CompassSlots{};
    if (shown != m_slots.load())
        m_slots.store(shown);
}
} // namespace Coop::Native
