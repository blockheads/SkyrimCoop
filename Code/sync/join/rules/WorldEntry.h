#pragma once
#include <join/rules/Arrival.h>
#include <join/rules/Install.h>

namespace Coop
{
struct EntryWindow
{
    bool host{};
    LoadResult load{};
    std::optional<InstallPhase> install;
    [[nodiscard]] bool Paused() const;
    [[nodiscard]] bool CanEnter(WorldId aNext, bool aUsed) const;
    [[nodiscard]] bool Follow(const Reload& aOrder, bool aUsed, ActorLife aLocal, ActorLife aSeat, EntryPhase aPhase,
                              WorldId aCurrent, bool aChatOnly, const GuestChoice* apChoice) const;
    [[nodiscard]] bool Submit(bool aImage) const;
    [[nodiscard]] bool Apply() const;
    [[nodiscard]] bool Reconcile(bool aSettled) const;
    [[nodiscard]] bool CancelOnDiscard() const;
};
[[nodiscard]] LoadStep MatchLoad(LoadResult aLoading, std::optional<SaveKey> aRequested,
                                 const LoadObservation& aReport);
struct InstallationReply
{
    EntryPhase phase{};
    bool depart{};
};
[[nodiscard]] std::optional<InstallationReply> ReportInstallation(InstallPhase aPhase, bool aSettled);
enum class StreamUse : uint8_t
{
    Ignore,
    Drop,
    Ahead,
    Current
};
[[nodiscard]] bool AcceptBackground(bool aInput, bool aLoad, bool aInstall);
[[nodiscard]] StreamUse ReceiveStream(bool aHost, bool aChatOnly, bool aInput, bool aLoad, bool aInstall, bool aAhead,
                                      bool aFirst, std::string_view aDigest, const EntryStatus& aEntry);
[[nodiscard]] EntryPhase MissingImage(bool aHasBase, bool aRetried);
[[nodiscard]] bool AcceptImage(const WorldSave* apRecords, SaveKey aKey, ActorLife aBody,
                               const std::optional<GuestChoice>& aChoice, std::string_view aGame);
} // namespace Coop
