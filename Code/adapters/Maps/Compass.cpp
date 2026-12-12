#include <Interface/CompassFrames.h>
#include <Interface/IMenu.h>
#include <Interface/UI.h>
#include <VersionDb.h>
#include <adapters/Maps/Map.h>
#include <adapters/Maps/Movie.h>
#include <cmath>
#include <utility>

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

void Name(GFxMovie& aMovie, uint32_t aIndex, const char* apName)
{
    const auto path = "_root.HUDMovieBaseInstance.CompassMarkerList." + std::to_string(aIndex);
    Movie::Set(aMovie, path + ".movie.partyName", Movie::String(apName));
}
} // namespace

// 51668 has resized the native array and finished filling all four values per marker.
void Map::BeforeCompass()
{
    const auto view = m_view.Read();
    if (!view || view->members.empty())
        return;
    POINTER_SKYRIMSE(CompassFrames, frames, 406118);
    if (!frames.Get() || !frames->player)
        return;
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
        return;
    const auto length = Movie::Read(*hud, "_root.HUDMovieBaseInstance.CompassTargetDataA.length");
    if (!length || !(*length >= 0 && *length <= 65536) || std::fmod(*length, 4.0) != 0)
        return;
    const auto start = static_cast<uint32_t>(*length);
    if (hud->SetVariableArray(5, kArray, start, m_values.data(), static_cast<uint32_t>(m_values.size()), 0))
    {
        m_start = start / 4;
        m_upload = view;
    }
}

void Map::AfterCompass(bool aDrew)
{
    const auto view = std::move(m_upload);
    if (!view && !m_previousCount)
        return;
    auto* hud = Hud();
    if (!hud)
        return;
    uint32_t count{};
    if (view && aDrew)
        for (const auto& [player, marker] : view->members)
            if (marker.bearing)
                Name(*hud, m_start + count++, marker.name.c_str());
    // Vanilla recycles HUD clips. Remove our labels from slots now used for something else.
    for (uint32_t i = m_previousStart; i < m_previousStart + m_previousCount; ++i)
        if (i < m_start || i >= m_start + count)
            Name(*hud, i, "");
    m_previousStart = count ? m_start : 0;
    m_previousCount = count;
    Movie::Set(*hud, "_root.HUDMovieBaseInstance.SkyrimCoopPartyCount", Movie::Number(count));
    Movie::Set(*hud, "_root.HUDMovieBaseInstance.SkyrimCoopPartyStart", Movie::Number(m_previousStart));
}
} // namespace Coop::Native
