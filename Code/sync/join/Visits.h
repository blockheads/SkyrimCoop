#pragma once
#include <core/Session.h>
#include <join/AdmissionTypes.h>
#include <join/Images.h>
#include <join/SavePort.h>
#include <join/rules/Personal.h>
#include <deque>
#include <functional>
#include <join/rules/Visits.h>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace Coop
{
struct Visitor
{
    EntryStatus status;
    Character selected;
    std::optional<uint64_t> since;
    PrivateImage target;
    std::vector<std::string> held;
    SaveTransfer::Stream stream;
    size_t offset{};
    VisitPath path{VisitPath::Joining};
    // Runtime only, pinned to this visitor's native save.
    uint64_t journalRevision{};
    std::vector<uint32_t> screenImages;
};

struct Capture
{
    SaveKey key;
    std::optional<uint64_t> since;
    std::string records; // Nonempty from submission until the matching pair arrives.
    SharedImage loaded;
    Bag loadedBindings; // The guest must inherit these lists from the same ESS.
    // One fresh ESS, with a private projection for each guest following that save.
    std::map<PlayerId, WorldSave> guests;
};

// Only the persistent part of a visit goes into ordinary saves. Transfers and pending
// selections can change without invalidating the published party.
class PartyRecords
{
  public:
    struct Progress
    {
        Progress() = default;
        Progress(CharacterId aCharacter, uint64_t aThrough, uint64_t aAccount = 0,
                 std::optional<CharacterSheet> aSheet = {});
        void SetSheet(std::optional<CharacterSheet> aSheet);

        CharacterId character{};
        uint64_t receivedThrough{};
        uint64_t account{};
        std::optional<CharacterSheet> sheet;
        bool actorPoolsNewer{};
        // Published with the accepted sheet. Frame and VM readers share this immutable subset.
        std::shared_ptr<const std::map<uint32_t, float>> counters;
    };
    struct Roster
    {
        StoryId story{};
        std::vector<Gift> rewards;
        std::map<CharacterId, Character> offline;
        std::map<PlayerId, Progress> playing;
    };

    explicit PartyRecords(StoryId aStory) : m_roster{aStory}
    {
    }
    [[nodiscard]] const Roster& Read() const
    {
        return m_roster;
    }
    [[nodiscard]] Roster& Edit()
    {
        m_published.reset();
        return m_roster;
    }
    // Only the order of the two owner reports changes. The cached sheet stays pinned.
    void UseActorPools(PlayerId aPlayer, bool aNewer)
    {
        m_roster.playing.at(aPlayer).actorPoolsNewer = aNewer;
    }
    void Practice(PlayerId aPlayer, const SkillUpdates& aSkills);
    [[nodiscard]] Personal::FieldResult ScriptFields(PlayerId aPlayer, const ScriptUpdates& aUpdates, bool aSettled);
    [[nodiscard]] bool MiscStats(PlayerId aPlayer, const std::string& aBytes);
    [[nodiscard]] std::shared_ptr<const std::string> Cached(uint64_t aInventoryVersion) const
    {
        return m_inventoryVersion == aInventoryVersion ? m_published : nullptr;
    }
    [[nodiscard]] std::shared_ptr<const std::string> Publish(uint64_t aInventoryVersion, std::string aBytes)
    {
        m_published = std::make_shared<const std::string>(std::move(aBytes));
        m_inventoryVersion = aInventoryVersion;
        return m_published;
    }

  private:
    Roster m_roster;
    uint64_t m_inventoryVersion{};
    std::shared_ptr<const std::string> m_published;
};

struct Visits
{
    Visits(Session& aSession, SaveLibrary& aLibrary)
        : records(static_cast<StoryId>(aSession.World())), m_session(aSession), m_out(aSession), m_library(aLibrary)
    {
    }
    [[nodiscard]] CharacterRoster Following() const;
    [[nodiscard]] bool Wait(PlayerId aPlayer, const Character& aChoice);
    [[nodiscard]] bool Enter(PlayerId aPlayer, Character aSelected, uint64_t aNow);
    [[nodiscard]] Visitor* Reply(PlayerId aPlayer, const EntryStatus& aReply);
    void Ready(PlayerId aPlayer, Visitor& aVisitor);
    void Leave(PlayerId aPlayer, std::optional<EntryPhase> aRefusal = {});
    void Abort(EntryPhase aReason);
    void PickUp(const std::vector<FilePickup>& aFiles, uint64_t aNow);
    void Transfer(uint64_t aNow);
    void AdvanceBackground(uint64_t aNow, const std::function<bool(PlayerId)>& aCanSend);
    [[nodiscard]] size_t Deferred() const { return m_deferred; }
    void Offer(PlayerId aPlayer, const SaveHeldRequest& aOffer);
    void Stage(SharedImage aImage);
    [[nodiscard]] std::optional<SharedImage> Distribution() const;
    [[nodiscard]] size_t Superseded() const
    {
        return m_superseded;
    }
    void Distribute(PreparedWorld aSave);

    // Until Ready, a wipe waiter joins from the original choice even if the host loads twice.
    CharacterRoster waiting;
    std::map<PlayerId, Visitor> visitors;
    std::optional<Capture> capture;
    PartyRecords records;
    [[nodiscard]] bool Playing(PlayerId aPlayer) const
    {
        return records.Read().playing.contains(aPlayer);
    }
    [[nodiscard]] CharacterPresence Presence(CharacterId aId) const;
    [[nodiscard]] std::optional<Character> Preview(const Character& aCharacter) const;

  private:
    Session& m_session;
    HostOutput m_out;
    SaveLibrary& m_library;
    struct Recipient
    {
        PlayerId player{};
        size_t offset{};
    };
    struct Upload
    {
        SaveTransfer::Stream stream;
        std::deque<Recipient> recipients;
    };
    std::map<PlayerId, std::vector<std::string>> m_held;
    Upload m_upload;
    size_t m_superseded{}, m_deferred{};
    uint64_t m_nextPiece{};
    [[nodiscard]] std::vector<ReservedActor> Reservations() const;
    [[nodiscard]] bool Start(PlayerId aPlayer, Visitor& aVisitor);
};
} // namespace Coop
