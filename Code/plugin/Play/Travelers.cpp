#include <Play/Character.h>
#include <Play/Storage.h>
#include <Play/Travelers.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/Profile.h>
#include <adapters/Saves/Progress.h>
#include <adapters/World/GlobalForms.h>
#include <algorithm>
#include <array>
#include <bcrypt.h>
#include <bit>
#include <chrono>
#include <copy/rules/Population.h>
#include <filesystem>
#include <join/Installation.h>
#include <join/rules/Arrival.h>
#include <mutex>
#include <spdlog/spdlog.h>
#include <string>
#include <utility>
#include <windows.h>

namespace Coop::Runtime
{
uint64_t Travelers::RandomId()
{
    m_problem = {};
    uint64_t value{};
    do
    {
        std::array<unsigned char, sizeof(value)> bytes{};
        if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        {
            m_problem = "Windows could not generate a new identifier.";
            return 0;
        }
        value = std::bit_cast<uint64_t>(bytes);
    } while (!value);
    return value;
}

CharacterId Travelers::NewCharacterId()
{
    return CharacterId{RandomId()};
}

WorldId Travelers::NewWorldId()
{
    return WorldId{RandomId()};
}

bool Travelers::Bind(uint64_t aAccount)
{
    m_problem = {};
    if (!aAccount || (m_account && aAccount != m_account))
    {
        m_problem = "The local Steam account is unavailable or has changed.";
        return false;
    }
    m_account = aAccount;
    return true;
}

std::optional<Character> Travelers::Failed(std::string_view aProblem)
{
    m_problem = aProblem;
    return {};
}

std::optional<Character> Travelers::CapturePlayer(uint64_t aAccount, CharacterId aId, StoryId aStory, ActorLife aBody)
{
    if (!Bind(aAccount))
        return {};
    if (aId == CharacterId{} || aBody.actor == SubjectId{} || aBody.life == LifeId{})
        return Failed("The player has no character or actor identity.");
    if (Native::ReadingItems())
        return Failed("Close the inventory menu before bringing this character.");
    const auto alive = Native::PlayerAlive();
    if (!alive.has_value())
        return Failed("Wait for Skyrim to finish loading the player.");

    auto read = ReadCharacter(Saves().Player());
    if (!read.sheet)
        return Failed(read.problem);
    Character player{aId, aBody, Native::ReadBag(), aStory, 0, *alive, aAccount, std::move(read.sheet)};
    if (!ValidCharacter(player))
        return Failed("Skyrim returned an incomplete character or inventory.");
    return player;
}

std::optional<Character> Travelers::FromSave(uint64_t aAccount, const WorldSave* apRecords, ActorLife aBody,
                                             TravelerUse aUse)
{
    auto identity = DecideTraveler(aUse, aAccount, apRecords);
    if (!identity)
        return Failed("The saved player could not be verified for this Steam account.");
    if (identity->id == CharacterId{})
    {
        identity->id = NewCharacterId();
        if (identity->id == CharacterId{})
            return {};
    }
    else if (apRecords)
    {
        // DecideTraveler verified this saved player. Relearn only the keys. Solo play may have changed the values.
        const auto& rows = apRecords->characters;
        const auto player = std::ranges::find(rows, identity->id, &Character::id);
        if (player != rows.end())
        {
            const auto& sheet = player->sheet;
            if (sheet)
                Native::RememberCounters(sheet->personal.counters);
        }
    }
    if (identity->newStory)
    {
        identity->story = StoryId{RandomId()};
        if (identity->story == StoryId{})
            return {};
    }
    return CapturePlayer(aAccount, identity->id, identity->story, aBody);
}

std::optional<Character> Travelers::HostPlayer(uint64_t aAccount, const WorldSave* apRecords)
{
    return FromSave(aAccount, apRecords, {PlayerSubject(PlayerId{1}), LifeId{1}}, TravelerUse::Host);
}

std::optional<Character> Travelers::CurrentPlayer(uint64_t aAccount, const WorldSave* apRecords, ActorLife aBody)
{
    return FromSave(aAccount, apRecords, aBody, TravelerUse::Import);
}

const LocalCharacters* Travelers::Profiles()
{
    if (m_profiles)
        return &*m_profiles;
    auto directory = Native::ProfileDirectory();
    if (directory.empty())
    {
        m_problem = "Skyrim could not locate the local character folder.";
        return nullptr;
    }
    static std::once_flag s_logged;
    std::call_once(s_logged, [&directory] {
        const auto path = directory.u8string();
        spdlog::info("Local character directory {}", std::string(path.begin(), path.end()));
    });
    return &m_profiles.emplace(std::move(directory));
}

std::vector<Character> Travelers::Load(uint64_t aAccount)
{
    if (!Bind(aAccount))
        return {};
    const auto* profiles = Profiles();
    if (!profiles)
        return {};
    return profiles->Load(aAccount, [](const std::filesystem::path& aPath) {
        spdlog::warn("Skipped unreadable local character {}", aPath.filename().string());
    });
}

ProgressStamp Travelers::ProgressRevision()
{
    static_cast<void>(Native::WatchProgress());
    return {Native::ProgressRevision(), Native::SkillUses()};
}

std::optional<SkillExperience> Travelers::ReadPractice()
{
    if (Native::Creation::RaceMenu() || !Native::PlayerAlive().has_value())
        return {};
    return Native::ReadPractice();
}

QuestStates Travelers::ReadScriptFields()
{
    if (Native::Creation::RaceMenu() || !Native::PlayerAlive().has_value())
        return {};
    return PlayerState::ReadScriptFields();
}

std::optional<Character> Travelers::ReadProgress(const Character& aSelected, ActorLife aBody, bool aHosting)
{
    if (Native::Creation::RaceMenu())
        return {};
    if (!aHosting)
    {
        using namespace std::chrono;
        const auto start = steady_clock::now();
        auto read = CapturePlayer(aSelected.account, aSelected.id, aSelected.lastWorld, aBody);
        spdlog::debug("Local character read took {} us",
                      duration_cast<microseconds>(steady_clock::now() - start).count());
        return read;
    }
    if (Native::ReadingItems())
        return {};
    Character seen;
    seen.body = aBody;
    seen.sheet = ReadCharacter(Saves().Player()).sheet;
    return seen;
}

bool Travelers::Stored(const Character& aCharacter)
{
    if (!OwnsTraveler(m_account, aCharacter))
        return false;
    const auto* profiles = Profiles();
    return profiles && profiles->Matches(aCharacter);
}

bool Travelers::Store(const Character& aCharacter)
{
    using namespace std::chrono;
    const auto start = steady_clock::now();
    size_t bytes{};
    bool stored = false;
    m_problem = {};
    if (!OwnsTraveler(m_account, aCharacter))
        m_problem = "This character does not belong to the local Steam account.";
    else if (const auto* profiles = Profiles())
    {
        stored = profiles->Store(aCharacter, &bytes);
        if (!stored)
            m_problem = "The local character could not be saved.";
    }
    const auto elapsed = duration_cast<microseconds>(steady_clock::now() - start);
    spdlog::debug("Local character store took {} us, encoded {} bytes, saved {}", elapsed.count(), bytes, stored);
    return stored;
}
} // namespace Coop::Runtime
