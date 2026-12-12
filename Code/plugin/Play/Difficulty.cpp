#include <Intercepts/Difficulty.h>
#include <Play/Difficulty.h>
#include <adapters/Interface/Difficulty.h>
#include <atomic>
#include <game/Game.h>
#include <tools/PartyTools.h>

namespace Coop::Runtime
{
namespace
{
struct GuestSettings
{
    uint32_t personal;
    uint32_t target;
};

// No session or player pointer crosses the callback boundary.
std::atomic<GuestSettings> s_guest{};
std::atomic<bool> s_changed{};

int32_t GuestChoice(int32_t aChoice) noexcept
{
    const auto settings = s_guest.load();
    const auto change = FollowDifficulty(static_cast<uint32_t>(aChoice), settings.target, settings.personal);
    if (!change.apply)
        return aChoice;

    // Journal 53310 has already changed the preference. 40563 still has to set the player.
    Native::SetDifficultyPreference(*change.apply);
    s_changed = true;
    return static_cast<int32_t>(*change.apply);
}

bool PersonalSetting(const Setting& aSetting, Setting& aCopy) noexcept
{
    return Native::CopyDifficultySetting(aSetting, aCopy, s_guest.load().personal);
}

constexpr Hooks::DifficultyCallbacks kGuest{.before = GuestChoice, .forWrite = PersonalSetting};
constexpr Hooks::DifficultyCallbacks kHost{.after = []() noexcept { s_changed = true; }};
} // namespace

void Difficulty::Begin() noexcept
{
    if (m_personal)
        return;
    m_personal = Native::DifficultyPreference();
    s_guest.store({*m_personal, *m_personal});
    s_changed = false;
    Hooks::SetDifficultyCallbacks(&kGuest);
}

void Difficulty::Update(Game* apGame, bool aHost)
{
    if (!apGame)
        return; // The same visit can span a gap between worlds.
    const bool first = m_last.world == WorldId{};
    if (first && aHost)
    {
        s_changed = false;
        Hooks::SetDifficultyCallbacks(&kHost);
    }
    if (first && !aHost)
        Begin();

    auto& tools = apGame->Tools();
    const bool changed = s_changed.exchange(false);
    std::optional<uint32_t> native;
    if (aHost && (first || changed))
        native = Native::PlayerDifficulty();
    if (!aHost && changed && m_last.world == apGame->World() && m_last.value)
        tools.Refuse(kHostDifficultyOnly);

    m_last = SyncDifficulty(m_last, apGame->World(), aHost, tools.Difficulty(), native);
    if (m_last.publish)
        tools.ChooseDifficulty(*m_last.publish);
    if (m_last.apply)
    {
        if (m_personal)
            s_guest.store({*m_personal, *m_last.apply});
        Native::ApplyDifficulty(*m_last.apply);
    }
}

void Difficulty::Stop() noexcept
{
    if (!m_personal && m_last.world == WorldId{})
        return;
    if (const auto restore = FollowDifficulty({}, {}, m_personal).apply)
    {
        s_guest.store({*restore, *restore});
        Native::ApplyDifficulty(*restore);
    }
    Hooks::SetDifficultyCallbacks(nullptr);
    m_personal.reset();
    m_last = {};
}
} // namespace Coop::Runtime
