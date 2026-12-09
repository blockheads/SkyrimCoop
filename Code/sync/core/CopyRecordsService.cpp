#include <core/CopyRecordsService.h>

#include <core/FormIdComponent.h>
#include <core/LocalComponent.h>
#include <core/PlayerComponent.h>
#include <core/Profile.h>
#include <core/RecordDeclaredEvent.h>
#include <core/SessionIds.h>
#include <core/UpdateEvent.h>
#include <core/DisconnectedEvent.h>
#include <Messages/CharacterMessages.h>
#include <core/TransportService.h>
#include <core/World.h>

CopyRecordsService::CopyRecordsService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, CopyRecords& aRecords) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
    , m_records(aRecords)
{
    m_records.AskWith([this](uint32_t aId, RecordKind aKind) { Ask(aId, aKind); });
    m_records.SendWith([this](uint32_t aId, const RecordPart& acPart) {
        if (!m_transport.IsConnected())
            return;
        RecordRequest request;
        request.Id = aId;
        request.Part = acPart;
        m_transport.Send(request);
    });
    m_records.FindWith([](uint32_t aId) { return Utils::GetFormIdBySessionId(aId); });
    for (const Row& cRow : CopyRows())
    {
        m_records.Follow(cRow);
        if (!cRow.Listen)
            continue;
        auto& changed = *m_changed.emplace_back(
            std::make_unique<Row::Changed_t>([this, cKind = cRow.Kind](uint32_t aFormId) { OnChanged(cKind, aFormId); }));
        m_connections.push_back(cRow.Listen(aDispatcher, changed));
    }
    Listen<UpdateEvent, &CopyRecordsService::OnUpdate>(m_connections, aDispatcher, this);
    Listen<NotifyRecord, &CopyRecordsService::OnNotifyRecord>(m_connections, aDispatcher, this);
    Listen<NotifyRecordAsk, &CopyRecordsService::OnNotifyRecordAsk>(m_connections, aDispatcher, this);
    Listen<NotifyCharacterSpawn, &CopyRecordsService::OnCharacterSpawn>(m_connections, aDispatcher, this);
    Listen<NotifyRemoveCharacter, &CopyRecordsService::OnRemoveCharacter>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &CopyRecordsService::OnDisconnected>(m_connections, aDispatcher, this);
}

CopyRecordsService::~CopyRecordsService() noexcept
{
    m_records.SendWith({});
    m_records.AskWith({});
    m_records.FindWith({});
}

void CopyRecordsService::OnUpdate(const UpdateEvent&) noexcept
{
    PROFILE_ZONE("CopyRecordsService::OnUpdate");
    if (m_transport.IsConnected())
        for (auto&& [cEntity, cForm, cLocal] : m_world.view<FormIdComponent, LocalComponent>().each())
        {
            const bool cPlayer = m_world.all_of<PlayerComponent>(cEntity);
            for (const RecordKind cKind : m_records.ReadEveryFrame(cLocal.Id, cForm.Id, cPlayer))
                m_world.GetDispatcher().trigger(RecordDeclaredEvent{cForm.Id, cKind, cPlayer});
        }
    m_records.Retry();
}

void CopyRecordsService::OnChanged(RecordKind aKind, uint32_t aFormId) noexcept
{
    const auto cEntity = m_world.GetActorIndex().ByForm<LocalComponent>(aFormId);
    if (!m_transport.IsConnected() || cEntity == entt::null)
        return;
    const bool cPlayer = m_world.all_of<PlayerComponent>(cEntity);
    if (m_records.Read(m_world.get<LocalComponent>(cEntity).Id, aFormId, cPlayer, aKind))
        m_world.GetDispatcher().trigger(RecordDeclaredEvent{aFormId, aKind, cPlayer});
}

void CopyRecordsService::Ask(uint32_t aId, RecordKind aKind) const noexcept
{
    RecordAskRequest request;
    request.Id = aId;
    request.Kind = aKind;
    m_transport.Send(request);
}

void CopyRecordsService::OnNotifyRecord(const NotifyRecord& acMessage) noexcept
{
    m_records.Take(acMessage.Id, acMessage.Part);
}

void CopyRecordsService::OnNotifyRecordAsk(const NotifyRecordAsk& acMessage) noexcept
{
    // Only its owner answers: the host sent this to the owner it knew, which may have changed since.
    if (m_world.GetActorIndex().BySession<LocalComponent>(acMessage.Id) != entt::null)
        m_records.DeclareAgain(acMessage.Id, acMessage.Kind);
}

void CopyRecordsService::OnCharacterSpawn(const NotifyCharacterSpawn& acMessage) noexcept
{
    for (const RecordPart& cPart : acMessage.Record.Parts)
        m_records.Take(acMessage.SessionId, cPart);
}

void CopyRecordsService::OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) noexcept
{
    m_records.Forget(acMessage.SessionId);
}

void CopyRecordsService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_records.Clear();
}
