#pragma once
#include <animation/Animation.h>
#include <animation/HostGraphs.h>
#include <combat/Combat.h>
#include <combat/HostCombat.h>
#include <copy/Copies.h>
#include <copy/HostActors.h>
#include <core/GameLoop.h>
#include <core/PlaybackClock.h>
#include <crime/Crime.h>
#include <death/Deaths.h>
#include <death/HostDeaths.h>
#include <dialogue/Dialogue.h>
#include <dialogue/HostDialogue.h>
#include <followers/Followers.h>
#include <head_tracking/HeadTracking.h>
#include <holders/Holders.h>
#include <functional>
#include <holders/HostHolders.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <join/Visits.h>
#include <join/WorldLoad.h>
#include <kill_moves/HostPairs.h>
#include <kill_moves/KillMoves.h>
#include <magic/HostMagic.h>
#include <magic/Magic.h>
#include <maps/HostMap.h>
#include <maps/PartyMap.h>
#include <mounts/HostMounts.h>
#include <mounts/Mounts.h>
#include <movement/HostMotion.h>
#include <movement/Motion.h>
#include <optional>
#include <party/OwnershipTypes.h>
#include <party/Rewards.h>
#include <physics/Bodies.h>
#include <physics/HostBodies.h>
#include <quests/HostQuests.h>
#include <quests/Quests.h>
#include <scenes/Scenes.h>
#include <scripts/Scripts.h>
#include <stealth/HostStealth.h>
#include <stealth/Stealth.h>
#include <string>
#include <string_view>
#include <time/HostTime.h>
#include <time/PartyTime.h>
#include <tools/HostTools.h>
#include <tools/PartyTools.h>
#include <travel/HostTravel.h>
#include <travel/Travel.h>
#include <world/HostObjects.h>
#include <world/WorldObjects.h>

namespace Coop
{
// The ports outlive the game. A missing presentation port leaves that feature headless.
struct GamePorts
{
    InventoryPort& inventory;
    CopyPort* copies{};
    const CellPort* cells{};
    MovementPort* movement{};
    AnimationPort* animation{};
    SavePort* saves{};
    MountPort* mounts{};
    KillMovePort* kills{};
    HolderPort* holders{};
    TimePort* time{};
    CombatPort* combat{};
    TravelPort* travel{};
    TravelCompanions* companions{};
    DialoguePort* dialogue{};
    DeathPort* death{};
    BodyPort* physics{};
    WorldPort* objects{};
    MagicPort* magic{};
    ScriptPort* scripts{};
    CrimePort* crime{};
    FollowerPort* followers{};
    StealthPort* stealth{};
    TrackingPort* tracking{};
    RewardPort* rewards{};
    QuestPort* quests{};
    MapPort* maps{};
    ScenePort* scenes{};
    DeveloperPort* developer{};
    std::shared_ptr<SaveLibrary> library{std::make_shared<SaveLibrary>()};
};

// The listener outlives each loaded world. Only the transport binds authenticated senders.
class Game
{
  public:
    Game(WorldId aWorld, PlayerId aLocal, PlayerId aHost, ActorLife aActor, const GamePorts& aPorts);
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;
    Game(Game&&) = delete;
    Game& operator=(Game&&) = delete;
    [[nodiscard]] LandingCounts SpellCounts() const
    {
        auto counts = m_live->magic.Counts();
        if (m_live->host)
        {
            counts.rejected = m_live->host->magic.Rejected();
            counts.skippedPerks += m_live->host->magic.SkippedPerks();
        }
        return counts;
    }
    [[nodiscard]] CombatLosses LostCombatWork() const
    {
        return m_live->combat.Losses();
    }
    // With no player, any living party member counts (waiting, travel and respawn).
    [[nodiscard]] bool InCombat(PlayerId aPlayer = {}) const
    {
        return m_live->combat.InCombat(m_live->copies.View(loop), aPlayer);
    }
    [[nodiscard]] Dialogue& Conversations()
    {
        return m_live->dialogue;
    }
    void Spoken(NpcSpeech aSpeech);
    [[nodiscard]] std::shared_ptr<QuestInput> JournalInput() const
    {
        return m_live->quests.Input();
    }
    [[nodiscard]] std::shared_ptr<ScriptCallbacks> ScriptInput() const
    {
        return m_live->scripts.Input();
    }
    [[nodiscard]] std::shared_ptr<SceneCallbacks> ScreenInput() const
    {
        return m_live->scenes.Input();
    }
    [[nodiscard]] std::shared_ptr<ScreenPlayback> Screen() const
    {
        return m_live->scenes.Playback();
    }
    [[nodiscard]] Followers& Companions()
    {
        return m_live->followers;
    }
    void FollowerChanged(FollowerEvent aEvent);
    [[nodiscard]] Deaths& Life()
    {
        return m_live->deaths;
    }
    [[nodiscard]] const Deaths& Life() const
    {
        return m_live->deaths;
    }
    [[nodiscard]] const Bodies& Physics() const
    {
        return m_live->physics;
    }
    [[nodiscard]] Motion& Movement()
    {
        return m_live->motion;
    }
    [[nodiscard]] WorldObjects& Objects()
    {
        return m_live->objects;
    }
    [[nodiscard]] size_t StoryRewardCount() const
    {
        return m_live->host ? m_live->host->visits.records.Read().rewards.size() : 0;
    }
    [[nodiscard]] ObjectCounts CountObjects() const
    {
        return m_live->host ? m_live->host->objects.Counts() : ObjectCounts{};
    }
    [[nodiscard]] PartyMap& Maps()
    {
        return m_live->maps;
    }
    void MoveGuest(const GuestMove& aMove);
    [[nodiscard]] Travel& Trips()
    {
        return m_live->travel;
    }
    [[nodiscard]] Mounts& Rides()
    {
        return m_live->mounts;
    }
    [[nodiscard]] KillMoves& Kills()
    {
        return m_live->kills;
    }
    [[nodiscard]] Animation& Graphs()
    {
        return m_live->animation;
    }
    [[nodiscard]] Copies& Actors()
    {
        return m_live->copies;
    }
    [[nodiscard]] bool OpenHost(const Character& aCharacter, const WorldSave* apRecords);
    [[nodiscard]] bool NeedsRewardSheet() const
    {
        return m_live->rewards.NeedsSheet();
    }
    void ReportPractice(CharacterId aId, ActorLife aBody, SkillUpdates aSkills);
    void ReportCharacter(CharacterId aId, ActorLife aBody, CharacterSheet aSheet);
    [[nodiscard]] std::optional<Character> PlayingCharacter(PlayerId aPlayer) const;
    [[nodiscard]] std::vector<Character> SavedCharacters(uint64_t aAccount) const;
    [[nodiscard]] std::optional<Character> Preview(const Character& aCharacter) const;
    [[nodiscard]] bool Enter(PlayerId aPlayer, const Character& aCharacter);
    // An item requests credit. A native change records the input that already ran on the host.
    [[nodiscard]] bool Grant(Gift aGift);
    // Ordinary saves use Skyrim's own file request. Keep the record at the same serial boundary.
    [[nodiscard]] std::shared_ptr<const std::string> SavingRecords();
    [[nodiscard]] GuestSamples SaveSamples() const;
    // A private image also pins the state of the running world at the native save boundary.
    [[nodiscard]] std::optional<WorldSave> SavePoint();
    [[nodiscard]] bool ResumeHost(WorldId aNext, const Character& aLocal, const WorldSave* apLoaded);
    void Distribute(PreparedWorld aSave);
    [[nodiscard]] std::optional<SharedImage> Distribution() const;
    [[nodiscard]] TransferStats Transfer() const;
    [[nodiscard]] std::map<PlayerId, BodyTraffic> BodyTrafficByViewer() const;
    void Files(FilePickup aPickup)
    {
        m_files.Post(std::move(aPickup));
    }
    void Loaded(LoadObservation aObservation)
    {
        m_load.Observe(aObservation);
    }
    [[nodiscard]] std::string_view LoadProblem() const
    {
        return m_load.Problem();
    }
    [[nodiscard]] LoadResult Loading() const
    {
        return m_load.Result();
    }
    [[nodiscard]] const EntryStatus& Entry() const
    {
        return m_load.Entry();
    }
    [[nodiscard]] bool AcceptingInput() const
    {
        return !Paused() && m_live->session.AcceptingInput();
    }
    void WaitForEntry(const std::optional<GuestChoice>& aChoice = {})
    {
        m_load.Begin(m_live->session, aChoice);
    }
    [[nodiscard]] bool CanReceivePlayer(CharacterId aCharacter = {}) const
    {
        return m_live->host && !Paused() && !m_live->host->crime.Returning(aCharacter) &&
               (!m_live->host->visits.capture || m_live->host->Wiped());
    }
    [[nodiscard]] bool HasSeat(PlayerId aPlayer) const
    {
        return m_live->host &&
               (m_live->host->visits.Playing(aPlayer) || m_live->host->visits.visitors.contains(aPlayer) ||
                m_live->host->visits.waiting.contains(aPlayer));
    }
    [[nodiscard]] StoryId Story() const
    {
        return m_live->host ? m_live->host->visits.records.Read().story : StoryId{};
    }
    [[nodiscard]] WorldId World() const
    {
        return m_live->session.World();
    }
    void SetPlayer(PlayerId aPlayer, Taker aTaker);
    void Leave(PlayerId aPlayer);
    [[nodiscard]] Connection Bind(PlayerId aSender) const
    {
        return m_live->session.Bind(aSender);
    }
    [[nodiscard]] std::vector<Packet> Outgoing(const std::function<bool(PlayerId)>& aCanSendBackground = {});
    [[nodiscard]] HostInventory* HostItems()
    {
        return !Paused() && m_live->host ? &m_live->host->inventory : nullptr;
    }
    [[nodiscard]] PartyTime& Time()
    {
        return m_live->time;
    }
    [[nodiscard]] PartyTools& Tools()
    {
        return m_live->tools;
    }
    [[nodiscard]] const PartyTools& Tools() const
    {
        return m_live->tools;
    }
    void Trained(const Lesson& aLesson);
    [[nodiscard]] Coop::Holders& Holders()
    {
        return m_live->holders;
    }
    [[nodiscard]] Inventory& Items()
    {
        return m_live->inventory;
    }
    [[nodiscard]] const Inventory& Items() const
    {
        return m_live->inventory;
    }
    void UpdateAt(uint64_t aNow, bool aFrozen = false);
    void BetweenFrames();
    // A disconnect in a native load cannot touch either world's references.
    void AbandonWorld()
    {
        m_live->kills.Callbacks()->Detach();
        m_cleanup = CopyCleanup::AfterLoad;
    }
    void CloseScreens();
    [[nodiscard]] bool ReleaseWorld();

  private:
    static constexpr GameLoop loop{};
    struct Host
    {
        Host(Session& aSession, KillMoves& aKills, const GamePorts& aPorts)
            : session(aSession), inventory(aSession), actors(aSession), motion(aSession, aPorts.cells), graphs(aSession),
              visits(aSession, *aPorts.library), mounts(aSession, activities), pairs(aSession, activities, aKills), deaths(aSession),
              tools(aSession), holders(aSession, aPorts.holders),
              time(aSession), combat(aSession), magic(aSession), stealth(aSession),
              travel(aSession), dialogue(aSession),
              physics(aSession, aPorts.physics, aPorts.cells, PhysicsWorld()),
              objects(aSession, [port = aPorts.physics](SubjectId id) { return port && port->Inspect(id); }),
              crime(aSession, aPorts.crime),
              followers(aSession, aPorts.followers), quests(aSession), maps(aSession), scenes(aSession, aPorts.scenes)
        {
        }
        Session& session;
        HostInventory inventory;
        HostActors actors;
        HostMotion motion;
        HostGraphs graphs;
        Visits visits;
        HostRewards rewards;
        void DeliverRewards();
        Activities activities;
        HostMounts mounts;
        HostPairs pairs;
        HostDeaths deaths;
        HostTools tools;
        HostHolders holders;
        HostTime time;
        HostCombat combat;
        HostMagic magic;
        HostStealth stealth;
        HostTravel travel;
        HostDialogue dialogue;
        HostBodies physics;
        HostObjects objects;
        HostCrime crime;
        HostFollowers followers;
        HostQuests quests;
        HostMap maps;
        HostScenes scenes;
        [[nodiscard]] BodyWorld PhysicsWorld();
        [[nodiscard]] bool Wiped() const
        {
            return deaths.Wiped(inventory.JoinOrder().size());
        }
        [[nodiscard]] bool Wait(PlayerId aPlayer, const Character& aChoice);
        void Fall(PlayerId aSender, const PlayerFall& aReport);
        void EndLife(ActorLife aBody, const Fatality* apCredit, ActorLife aKiller = {});
        void StopPair(ActorLife aBody);
        [[nodiscard]] bool OnPair(PlayerId aSender, const RequestMessage& aRequest);
        [[nodiscard]] ActorFacts Facts(SubjectId aId) const;
        void ReportFight(PlayerId aSender, const Fight& aFight);
        void AfterActorReport(PlayerId aSender, const ActorReport& aReport);
        void Retire(ActorLife aBody);
        [[nodiscard]] ActorRole GraphRole(ActorLife aBody) const;
        void ReportHorse(PlayerId aSender, const HorseReport& aReport);
        void Drive(const std::optional<DriveChange>& aChange);
        [[nodiscard]] Character Reported(PlayerId aPlayer) const;
        [[nodiscard]] Character Current(PlayerId aPlayer) const;
        [[nodiscard]] std::optional<PoolDamage> SampleDamage(PlayerId aPlayer, const Taker& aActor,
                                                             const PartyRecords::Progress& aProgress) const;
        [[nodiscard]] GuestSamples Samples(InventoryImage aImage) const;
        void Reply(PlayerId aPlayer, const EntryStatus& aReply);
        [[nodiscard]] const PartyRecords::Progress* ProgressFor(PlayerId aSender, CharacterId aId,
                                                               ActorLife aBody) const;
        void RecordPractice(PlayerId aSender, CharacterId aId, ActorLife aBody, const SkillUpdates& aSkills);
        void RecordFields(PlayerId aSender, const ScriptFieldUpdate& aFields, uint64_t aNow);
        void RecordCharacter(PlayerId aSender, CharacterId aId, ActorLife aBody, const CharacterSheet& aSheet,
                             uint64_t aThrough);
        [[nodiscard]] WorldSave Party(SaveKey aKey) const;
        [[nodiscard]] WorldSave Snapshot(SaveKey aKey) const;
        void RememberStory(const Capture& aSave, const std::vector<uint32_t>& aImages, uint32_t aControls);
        void Present(PlayerId aPlayer, const Visitor* apVisit);
        void OnRequest(PlayerId aSender, const RequestMessage& aRequest, Inventory& aLocal, uint64_t aNow);
        [[nodiscard]] std::vector<RestActor> RestActors(bool aNeeded) const;
        void ReportRest(RestRefusal aResult);
        [[nodiscard]] bool Fighting(const Taker& aPlayer) const
        {
            return aPlayer.alive && combat.Fighting(aPlayer.body);
        }
        void OnTravel(PlayerId aSender, const TravelRequest& aRequest, uint64_t aNow);
        bool OnTake(PlayerId aSender, const Take& aTap, Inventory& aLocal, bool aBought = false);
    };
    struct Live
    {
        Live(WorldId aWorld, PlayerId aLocal, PlayerId aHost, ActorLife aActor, GamePorts aPorts,
             std::optional<uint32_t> aDifficulty = {});
        void PublishFrame(uint64_t aNow);
        void RestBetweenFrames(const GamePorts& aPorts, uint64_t aNow);
        void PresentActors(const GamePorts& aPorts, uint64_t aNow);
        void ShowMap();
        void ObjectsBetweenFrames(WorldPort& aPort, uint64_t aNow);
        void UpdateStory(const GamePorts& aPorts, uint64_t aNow);
        void Talk(DialoguePort* apPort);
        void PublishScripts();
        void RunScripts(uint64_t aNow, WorldPort* apObjects);
        void CaptureMotion(uint64_t aNow);
        void RideNotice(const NotifyMessage& aNotice);
        [[nodiscard]] bool NativeSettled() const;
        void EndActivities(bool aReplaced, bool aDisconnecting = false);
        void Shutdown(bool aReplaced);
        Session session;
        PartyTools tools;
        PartyTime time;
        PlaybackClock clock;
        Inventory inventory;
        Copies copies;
        Motion motion;
        Animation animation;
        Mounts mounts;
        KillMoves kills;
        Coop::Holders holders;
        Combat combat;
        Magic magic;
        Stealth stealth;
        HeadTracking tracking;
        Travel travel;
        Dialogue dialogue;
        Deaths deaths;
        Bodies physics;
        WorldObjects objects;
        Scripts scripts;
        Rewards rewards;
        Crime crime;
        void UpdateCrime(Host& aHost);
        Followers followers;
        Quests quests;
        void QuestsBetweenFrames(QuestPort& aPort, uint64_t aNow);
        PartyMap maps;
        Scenes scenes;
        void FollowersBetweenFrames(uint64_t aNow);
        void PhysicsBetweenFrames(uint64_t aNow);
        std::optional<Host> host;
    };

    // Borrow one world for admission. A reload prepares its seats before the world is adopted.
    class Seats
    {
      public:
        explicit Seats(Live& aLive) : m_live(aLive)
        {
        }
        [[nodiscard]] bool OpenHost(const Character& aCharacter, const WorldSave* apRecords) const;
        [[nodiscard]] bool Join(PlayerId aPlayer, Taker aTaker, Bag aBag, CharacterId aId, BagSource aSource) const;

      private:
        Live& m_live;
    };

  protected:
    [[nodiscard]] std::optional<Seats> Active()
    {
        if (Paused())
            return {};
        return Seats{*m_live};
    }

  private:
    void SubmitInputs();
    void RouteRequest(Host& aHost, PlayerId aSender, const RequestMessage& aRequest);
    void Notice(const NotifyMessage& aNotice);
    void FinishRequests(Host& aHost);
    [[nodiscard]] bool Grant(Gift aGift, GrantCause aCause, std::optional<std::string> aFormName = {});
    void CollectGrants(Host& aHost);
    void OrderScript(Host& aHost, PlayerId aSender, const ScriptAction& aRequest);
    [[nodiscard]] bool ClearCopies();
    void NameImage();
    void TransferItems();
    void RecordTransfer(Host& aHost, PlayerId aPlayer, bool aCredited, const HolderResult& aResult);
    void ReturnEvidence(Host& aHost);
    void TravelNotice(const NotifyMessage& aNotice);
    void TravelBetweenFrames();
    void RecoverPlayers();
    [[nodiscard]] bool Paused() const
    {
        return m_load.Paused();
    }
    [[nodiscard]] bool NativeChangesPending() const;
    [[nodiscard]] bool ReadyToSave(const Host& aHost, const Capture* apCapture = nullptr) const;
    void CaptureSave(Host& aHost);
    void LeaveWorld(Live& aNext, const CharacterRoster& aRoster);
    void Adopt(std::unique_ptr<Live> aFresh);
    void Install(const WorldSave& aRecords);
    void Reload(const Coop::Reload& aReload);
    void ReplaceGuest(WorldId aWorld, ActorLife aLocal);
    GamePorts m_ports;
    PlayerId m_hostId;
    std::unique_ptr<Live> m_live;
    WorldLoad m_load;
    Posted<FilePickup> m_files;
    uint64_t m_now{};
    bool m_running{};
    std::optional<std::set<PlayerId>> m_leaveAfterTransfer;
    CopyCleanup m_cleanup{CopyCleanup::Leave};
};
} // namespace Coop
