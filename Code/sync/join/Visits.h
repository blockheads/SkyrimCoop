#pragma once
#include <core/Session.h>
#include <join/Images.h>
#include <join/SavePort.h>

namespace Coop
{
struct Visitor
{
    EntryStatus status;
    Character selected;
    uint64_t since{};
    SaveTransfer::Stream stream;
    size_t offset{};
    bool awaitingWorld{};
    RestoredBody body;
};

struct Capture
{
    SaveKey key;
    uint64_t since{};
    std::string records;
    // One fresh ESS, with a private projection for each guest following that save.
    std::map<PlayerId, WorldSave> guests;
};

struct Visits
{
    explicit Visits(Session& aSession)
        : story(static_cast<StoryId>(aSession.World())), m_session(aSession), m_out(aSession)
    {
    }
    [[nodiscard]] bool Enter(PlayerId aPlayer, Character aSelected, uint64_t aNow);
    [[nodiscard]] Visitor* Reply(PlayerId aPlayer, const EntryStatus& aReply);
    void Ready(PlayerId aPlayer, Visitor& aVisitor);
    void Reject(PlayerId aPlayer, EntryPhase aReason);
    void Cancel(PlayerId aPlayer);
    void Abort(SaveResult aResult, EntryPhase aReason);
    void PickUp(const std::vector<FilePickup>& aFiles, uint64_t aNow);
    void Transfer(uint64_t aNow);

    std::map<PlayerId, Visitor> visitors;
    std::optional<Capture> capture;
    SaveResult saving{SaveResult::Waiting};
    StoryId story{};
    std::vector<Gift> rewards;
    std::map<CharacterId, Character> offline;
    struct Progress
    {
        CharacterId character{};
        uint64_t receivedThrough{};
        uint64_t account{};
        std::optional<CharacterSheet> sheet;
    };
    std::map<PlayerId, Progress> playing;
    [[nodiscard]] bool Present(CharacterId aId) const;
    [[nodiscard]] std::optional<Character> Preview(const Character& aCharacter) const;

  private:
    Session& m_session;
    HostOutput m_out;
};
} // namespace Coop
