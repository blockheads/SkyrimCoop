#include <AI/AIProcess.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESTopic.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Dialogue/Conversations.h>
#include <adapters/Dialogue/LineJudgement.h>
#include <algorithm>
#include <cmath>

namespace Coop::Native
{
namespace
{
thread_local bool s_starting;
thread_local const DialogueContext* s_context;
thread_local std::vector<uint32_t>* s_topics;

uint32_t Id(const TESForm* apForm)
{
    return apForm ? apForm->formID : 0;
}

bool SameSpeaker(const MenuTopicManager* apManager, Actor* apActor)
{
    return apActor && apManager && apManager->speaker == apActor->GetHandle().handle.iBits;
}

} // namespace

const DialogueContext* ActiveLine() noexcept
{
    return s_context;
}

LineJudgement::LineJudgement(const TESTopic& aTopic, Actor& aSpeaker, Actor& aCharacter, const LineCause& aCandidate)
    : m_context{{aCandidate.conversation, aCandidate.speaker, aCandidate.player, aCandidate.character, aTopic.formID,
                 0, Id(aTopic.ownerQuest), aCandidate.step, true},
                &aSpeaker,
                &aCharacter},
      m_scope(s_context, &m_context)
{
}

bool Conversations::Bind(const CopyView& aActors, std::span<const ActorSource> aSources, ActorLife aSpeaking)
{
    const auto input = m_input();
    if (!input || !input->CanAct())
        return false;
    const auto previous = m_roster.Read();
    if (previous && previous->Current(aActors, aSources, aSpeaking))
        return true;
    if (!previous)
        m_roster.Reset();
    auto roster = std::make_shared<DialogueRoster>(DialogueRoster::Bind(aActors, aSources, aSpeaking));
    if (!input->CanAct() || m_input() != input)
        return false;
    m_roster.Publish(std::move(roster));
    return m_roster.Read() != nullptr;
}

void Conversations::Detach()
{
    m_roster.Detach();
    m_mirror = false;
    m_closing = false;
    m_shown = false;
    m_display.store(nullptr);
    m_target.store(nullptr);
    m_begun.store(nullptr);
    m_build.store(nullptr);
}

void Conversations::Reset(bool aReplaced)
{
    if (!aReplaced)
    {
        if (m_display.load() || m_mirror)
            Hide();
        if (m_target.load())
            End();
    }
    Detach();
    m_lines.clear();
    m_judged.reset();
    m_candidates.clear();
    m_rollover = false;
}

Reference Conversations::Resolve(ActorLife aBody) const
{
    const auto roster = m_roster.Read();
    if (!roster || aBody.actor == SubjectId{})
        return {};
    if (const auto it = roster->sources.find(aBody.actor); it != roster->sources.end() && it->second.body == aBody)
        return it->second.handle || aBody == roster->player ? Reference(it->second) : Reference{};
    if (const auto it = roster->copies.find(aBody.actor); it != roster->copies.end() && it->second.body == aBody)
        return m_actors.Resolve(it->second);
    return {};
}

ActorLife Conversations::Identify(Actor* apActor, const DialogueRoster& aRoster) const
{
    if (!apActor)
        return {};
    if (apActor == PlayerCharacter::Get())
        return aRoster.player;
    if (const auto key = m_actors.Key(apActor); key && key->world == aRoster.world)
        return key->body;
    for (const auto& [id, source] : aRoster.sources)
        if (source.form == apActor->formID && source.handle && source.handle == apActor->GetHandle().handle.iBits)
            return source.body;
    return {};
}

std::optional<float> Conversations::Distance(ActorLife aSpeaker, ActorLife aPlayer)
{
    const auto speaker = Resolve(aSpeaker);
    const auto player = Resolve(aPlayer);
    if (!speaker.Get() || !player.Get())
        return {};
    const auto* from = speaker.Get()->parentCell;
    const auto* to = player.Get()->parentCell;
    if (!from || !to || (from != to && (!from->worldspace || from->worldspace != to->worldspace)))
        return {};
    const auto& a = speaker.Get()->position;
    const auto& b = player.Get()->position;
    return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
}

std::pair<ActorLife, ActorLife> Conversations::Interaction(Actor* apActor) const
{
    if (const auto roster = m_roster.Read())
        return {roster->player, Identify(apActor, *roster)};
    return {};
}

bool Conversations::OtherPlayer(Actor* apActor) const
{
    const auto input = m_input();
    const auto roster = m_roster.Read();
    if (!input || !input->CanAct() || !roster || !apActor || apActor == PlayerCharacter::Get())
        return false;
    return roster->HasPlayer(m_actors.Key(apActor));
}

bool Conversations::SuppressNpcDialogue(Actor* apActor) const
{
    const auto input = m_input();
    const auto roster = m_roster.Read();
    return DialogueRoster::SuppressNpcDialogue(input && input->CanAct(), roster.get(),
                                               apActor == PlayerCharacter::Get(),
                                               apActor ? m_actors.Key(apActor) : std::nullopt);
}

bool Conversations::Activate(TESObjectREFR* apTarget, TESObjectREFR* apUser)
{
    const auto* player = PlayerCharacter::Get();
    if (!player || !apTarget || apUser != player || apTarget->formType != Actor::Type)
        return false;
    auto* actor = static_cast<Actor*>(apTarget);
    const auto input = m_input();
    if (!input || !input->CanAct())
        return false;
    // 24715 can ignore the active speaker before it reaches 37200.
    const auto roster = m_roster.Read();
    const auto target = m_target.load();
    if (!roster)
        return false;
    const auto body = Identify(actor, *roster);
    const auto* cause = target ? &target->cause : nullptr;
    auto step = TalkTarget::Decide(*roster, body, cause);
    if (step == TalkActivation::Inspect)
    {
        const bool process = actor->currentProcess != nullptr;
        const bool dead = process && actor->IsDead();
        const TalkTarget facts{process, dead, process && !dead && actor->IsInCombat(), player->actorState.IsSneaking()};
        step = TalkTarget::Decide(*roster, body, cause, &facts);
        if (step == TalkActivation::CheckTalk)
        {
            ENGINE_FUNCTION(canTalk, 37469);
            step = TalkTarget::Decide(*roster, body, cause, &facts, canTalk(actor));
        }
    }
    if (step != TalkActivation::Vote)
        return false;
    input->Vote({DialogueAction::Talk, roster->player, body});
    return true;
}

bool Conversations::Asked(Actor* apActor, bool aForced, TESTopicInfo* apInfo, bool& aQueued)
{
    if (s_starting)
        return false;
    const auto input = m_input();
    if (!input)
        return false;
    const auto roster = m_roster.Read();
    if (!roster || !input->CanAct())
        return true;
    const auto actor = Identify(apActor, *roster);
    const bool player = std::ranges::any_of(roster->players, [&](const auto& aRow) { return aRow.second == actor; });
    const auto press =
        m_decide.talk(input->CanAct(), roster->local == roster->host, aForced, player, actor.actor != SubjectId{});
    aQueued = press == TalkPress::Force;
    if (press != TalkPress::Consume)
        input->Vote({press == TalkPress::Force ? DialogueAction::Force : DialogueAction::Talk,
                     roster->player,
                     actor,
                     {},
                     0,
                     0,
                     Id(apInfo)});
    return true;
}

bool Conversations::HideStart() const
{
    return DialogueWindow::Start(s_starting, m_mirror).hidden;
}

bool Conversations::Attach(Actor* apSpeaker, uint32_t aGreeting, bool aForced)
{
    ENGINE_FUNCTION(start, 37200);
    auto* greeting = aGreeting ? Cast<TESTopicInfo>(TESForm::GetById(aGreeting)) : nullptr;
    if (!apSpeaker || !apSpeaker->currentProcess || apSpeaker->IsDead() || apSpeaker->IsInCombat() ||
        (aGreeting && !greeting))
        return false;
    const ScopedSet hidden(s_starting, true);
    return start(apSpeaker, true, aForced, greeting) && SameSpeaker(MenuTopicManager::Get(), apSpeaker);
}

bool Conversations::Start(const LineCause& aCause, bool aForced)
{
    m_build.store(nullptr);
    m_judged.reset();
    m_lines.clear();
    m_shown = false;
    if (!SetTarget(aCause))
        return false;
    const auto actor = Resolve(aCause.speaker);
    return Attach(actor.Get(), aCause.info, aForced);
}

uint64_t Conversations::Begin(TESTopicInfo* apInfo, int32_t aStage, uint32_t* apHandle, bool aAny,
                              Engine::SignatureOf<25616>* apReal)
{
    const auto input = m_input();
    const auto entry = LineRun::Enter(s_starting, m_mirror, input && input->CanAct(), apHandle != nullptr);
    if (entry == LineStep::Suppress)
        return 0;
    if (entry == LineStep::Native)
        return apReal(apInfo, aStage, apHandle, aAny);
    const Reference speaker(*apHandle);
    auto target = m_target.load();
    auto begun = m_begun.load();
    const auto plan = LineRun::Decide(aStage, *apHandle, Id(apInfo), Id(speaker.Get()), speaker.Get() != nullptr,
                                      m_actors.Mode(speaker.Get()), target.get(), begun.get());
    if (plan.step == LineStep::Suppress)
        return 0;
    if (plan.previous)
    {
        target = begun;
        m_begun.compare_exchange_strong(begun, nullptr);
    }
    if (plan.step == LineStep::Native)
        return apReal(apInfo, aStage, apHandle, aAny);
    const Reference player(target->player);
    DialogueContext context{target->cause, speaker.Get(), player.Get(), aStage};
    context.line.info = Id(apInfo);
    const auto* topic = apInfo ? apInfo->parentTopic : nullptr;
    context.line.topic = Id(topic);
    context.line.quest = topic ? Id(topic->ownerQuest) : 0;
    if (plan.remember)
        m_begun.store(std::make_shared<const Target>(Target{context.line, target->speaker, target->player}));
    const ScopedSet<const DialogueContext*> scope(s_context, &context);
    ++m_response;
    return apReal(apInfo, aStage, apHandle, aAny);
}

void Conversations::Topic(TESTopic* apTopic)
{
    if (s_topics && apTopic)
        s_topics->push_back(apTopic->formID);
}

uint64_t Conversations::Build(MenuTopicManager* apManager, Engine::SignatureOf<35287>* apReal)
{
    if (DialogueWindow::Start(s_starting, m_mirror).mirror && apManager)
    {
        const auto result = apReal(apManager);
        SeedMirror(*apManager);
        return result;
    }
    const auto target = m_target.load();
    if (!target || !apManager || apManager->speaker != target->speaker.handle)
        return apReal(apManager);
    const auto build = std::make_shared<BuildResult>();
    std::vector<uint32_t> calls;
    const auto result = [&] {
        const ScopedSet collect(s_topics, &calls);
        return apReal(apManager);
    }();
    const auto* last = apManager->lastSelectedDialogue;
    const auto* info = last ? last->parentTopicInfo : apManager->currentTopicInfo;
    std::vector<TopicOption> options;
    for (const auto* option : apManager->Options())
        options.push_back({Id(option->parentTopic), static_cast<bool>(option->hidden)});
    *build = TopicBuild::Candidates(std::move(calls), options,
                                   info && (info->flags & TESTopicInfo::kInvisibleContinue));
    m_shown = false;
    if (m_target.load() != target)
        return result;
    m_build.store(build);
    // 35282 clears a start with no options. A guest may have the only passing line.
    if (build->NeedsSeed(s_starting, apManager->dialogueList != nullptr, options.empty()))
    {
        const auto roster = m_roster.Read();
        const Reference speaker(target->speaker);
        if (roster && speaker.Get())
        {
            Judge(*apManager, speaker.Get(), *roster);
            if (const auto* line = TopicBuild::Seed(m_lines))
            {
                auto* topic = Cast<TESTopic>(TESForm::GetById(line->topic));
                auto* answer = Cast<TESTopicInfo>(TESForm::GetById(line->info));
                if (auto* option = apManager->BuildOption(topic, answer))
                    apManager->SetOptions({option});
            }
        }
    }
    return result;
}

void Conversations::Judge(MenuTopicManager& aManager, Actor* apSpeaker, const DialogueRoster& aRoster)
{
    const auto input = m_input();
    m_facts = input ? input->JudgementRevision() : 0;
    ++m_judgement;
    m_judged = m_build.load();
    m_candidates = aRoster.players;
    m_lines.clear();
    const auto target = m_target.load();
    if (!m_judged || !target)
        return;
    for (const auto id : m_judged->topics)
    {
        auto* topic = Cast<TESTopic>(TESForm::GetById(id));
        if (!topic)
            continue;
        for (const auto& [player, body] : aRoster.players)
        {
            const auto actor = Resolve(body);
            if (!actor.Get())
                continue;
            auto candidate = target->cause;
            candidate.player = player;
            candidate.character = body;
            const LineJudgement judging(*topic, *apSpeaker, *actor.Get(), candidate);
            auto* info = topic->LineFor(apSpeaker, actor.Get());
            if (auto* option = info ? aManager.BuildOption(topic, info) : nullptr)
            {
                const char* text = option->topicText.AsAscii();
                m_lines.push_back(
                    {player, {id, info->formID, Id(option->parentQuest), text ? text : "", option->neverSaid}});
                MenuTopicManager::Destroy(option);
            }
        }
    }
}

DialogueReading Conversations::Read(ActorLife aSpeaker)
{
    const auto roster = m_roster.Read();
    const auto speaker = Resolve(aSpeaker);
    auto* manager = MenuTopicManager::Get();
    if (!roster || !SameSpeaker(manager, speaker.Get()))
        return {};
    const bool process = speaker.Get()->currentProcess != nullptr;
    const bool dead = process && speaker.Get()->IsDead();
    if (!TopicBuild::KeepSpeaker(process, dead, process && !dead && speaker.Get()->IsInCombat(), manager->shutMenu))
        return {};
    const auto input = m_input();
    if (m_build.load() != m_judged || m_candidates != roster->players || (input && m_facts != input->JudgementRevision()))
        Judge(*manager, speaker.Get(), *roster);
    auto list = TopicBuild::CheckList(m_shown, m_judged != nullptr, !m_lines.empty());
    if (list == TopicList::Inspect)
        list = TopicBuild::CheckList(m_shown, m_judged != nullptr, !m_lines.empty(), !manager->Options().empty());
    if (list == TopicList::Close)
        return {};
    const auto* info = manager->currentTopicInfo;
    return {true, manager->rootTopicInfo != nullptr, manager->forceGoodbye, m_judged && m_judged->continued,
            m_shown.load(), manager->canSkip, Id(info), m_response.load(), m_lines, m_judged ? m_judgement : 0};
}

bool Conversations::Say(const LineCause& aCause)
{
    auto* manager = MenuTopicManager::Get();
    const auto speaker = Resolve(aCause.speaker);
    if (!SameSpeaker(manager, speaker.Get()) || !speaker.Get()->currentProcess || !manager->dialogueList || !m_judged ||
        m_build.load() != m_judged)
        return false;
    auto options = manager->Options();
    const auto chosen = std::ranges::find_if(options, [&](const auto* apOption) {
        return Id(apOption->parentTopic) == aCause.topic && Id(apOption->parentTopicInfo) == aCause.info;
    });
    const auto index = static_cast<uint32_t>(chosen - options.begin());
    if (chosen == options.end())
    {
        auto* topic = Cast<TESTopic>(TESForm::GetById(aCause.topic));
        auto* info = Cast<TESTopicInfo>(TESForm::GetById(aCause.info));
        auto* option = manager->BuildOption(topic, info);
        if (!option)
            return false;
        options.push_back(option);
        manager->SetOptions(options);
        if (manager->Options() != options)
            return false;
    }
    const auto input = m_input();
    if (!input || m_facts != input->JudgementRevision() || m_build.load() != m_judged || !SetTarget(aCause))
        return false;
    m_build.store(nullptr);
    m_shown = false;
    manager->Pick(index);
    return true;
}

void Conversations::Skip()
{
    if (auto* manager = MenuTopicManager::Get(); manager && manager->canSkip)
        manager->SkipLine();
}

void Conversations::End()
{
    const auto target = m_target.exchange(nullptr);
    auto* manager = MenuTopicManager::Get();
    if (target && manager && manager->speaker == target->speaker.handle)
    {
        const Reference speaker(target->speaker);
        if (speaker.Get() && speaker.Get()->currentProcess)
            manager->shutMenu = true;
        else
            manager->Clear();
    }
    m_build.store(nullptr);
    m_judged.reset();
    m_lines.clear();
}
} // namespace Coop::Native
