#include <CallSites.h>
#include <Play/CharacterMenu.h>
#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Creation.h>
#include <chrono>

namespace Coop::Runtime
{
MenuStatus CharacterMenu::Status() const
{
    using namespace std::chrono;
    const auto* game = m_network.Playing();
    const bool loading = Saves().ChangingWorld() || Native::Creation::Loading();
    const bool main = !loading && Native::Creation::MainMenu();
    return {.now = static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count()),
            .inGame = !loading && !main && Ready(),
            .mainMenu = main,
            .loading = loading,
            .readingItems = Native::ReadingItems(),
            .hasBackup = Saves().HasBackup(),
            .invalidRecords = Saves().InvalidRecords(),
            .hasGame = game != nullptr,
            .hasGuests = m_network.HasGuests(),
            .leaving = m_session.Leaving(),
            .stalled = m_session.Stalled(),
            .unverifiedCallers = Engine::UnverifiedCallers(),
            .entry = game ? game->Entry().phase : EntryPhase{},
            .worldLoad = game ? game->Loading() : LoadResult::Playing};
}

const std::optional<Catalogue>& CharacterMenu::Offer() const
{
    return m_network.Offer();
}

std::vector<Character> CharacterMenu::LoadProfiles(uint64_t aAccount)
{
    return m_session.Profiles().Load(aAccount);
}

PlayerCapture CharacterMenu::Capture(uint64_t aAccount, CharacterSourceRow aSource)
{
    // Only a solo import has a previous save. The host assigns the playable actor life.
    constexpr ActorLife local{SubjectId{kPlayerRef}, LifeId{1}};
    const auto saved = aSource == CharacterSourceRow::Current ? Saves().Archive().Open() : std::nullopt;
    auto& profiles = m_session.Profiles();
    return {profiles.CurrentPlayer(aAccount, saved ? &*saved : nullptr, local), std::string(profiles.Problem())};
}

bool CharacterMenu::BackUp()
{
    return Saves().BackUp();
}

void CharacterMenu::ForgetBackup()
{
    Saves().ForgetBackup();
}

bool CharacterMenu::StartCreation()
{
    return m_creator.Start();
}

CreationUpdate CharacterMenu::PumpCreation()
{
    const auto state = m_creator.Pump();
    return {state == NewCharacter::State::Creating, state == NewCharacter::State::Completed, m_creator.Displaced()};
}

void CharacterMenu::CancelCreation()
{
    m_creator.Cancel();
}

void CharacterMenu::Displaced()
{
    m_session.Displaced();
}

bool CharacterMenu::Choose(const Selection& aSelection)
{
    return m_network.Choose(aSelection);
}

void CharacterMenu::Selected()
{
    m_session.Selected();
}

void CharacterMenu::Leave(GuestDeparture aCause)
{
    m_session.Leave(aCause);
}
} // namespace Coop::Runtime
