#include <Ui/UiService.h>
#include <Ui/UiRenderer.h>

#include <RmlUi/Core.h>
#include <ui_models/PartyActivity.h>
#include <ui_models/UiModels.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <d3d11.h>
#include <filesystem>
#include <spdlog/spdlog.h>
#include <utility>

namespace
{
// RmlUi's clock and log.
struct UiSystem final : Rml::SystemInterface
{
    double GetElapsedTime() override
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_start).count();
    }

    bool LogMessage(Rml::Log::Type aType, const Rml::String& acMessage) override
    {
        switch (aType)
        {
        case Rml::Log::LT_ERROR:
        case Rml::Log::LT_ASSERT:
            spdlog::error("RmlUi: {}", acMessage);
            break;
        case Rml::Log::LT_WARNING:
            spdlog::warn("RmlUi: {}", acMessage);
            break;
        case Rml::Log::LT_INFO:
            spdlog::info("RmlUi: {}", acMessage);
            break;
        default:
            spdlog::debug("RmlUi: {}", acMessage);
            break;
        }
        return true;
    }

    const std::chrono::steady_clock::time_point m_start = std::chrono::steady_clock::now();
};

Rml::String UiDirectory() noexcept
{
    if (const char* pOverride = std::getenv("SKYRIMCOOP_UI_DIR"); pOverride && *pOverride)
        return pOverride;
    char path[MAX_PATH]{};
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    return (std::filesystem::path(path).parent_path() / "Data/SKSE/Plugins/SkyrimCoop/ui").string();
}

void CopyToClipboard(HWND aWindow, const Rml::String& acText) noexcept
{
    const int cLength = MultiByteToWideChar(CP_UTF8, 0, acText.c_str(), -1, nullptr, 0);
    if (cLength <= 0 || !OpenClipboard(aWindow))
        return;
    if (HGLOBAL hText = GlobalAlloc(GMEM_MOVEABLE, static_cast<size_t>(cLength) * sizeof(wchar_t)))
    {
        if (auto* pText = static_cast<wchar_t*>(GlobalLock(hText)))
        {
            const int cWritten = MultiByteToWideChar(CP_UTF8, 0, acText.c_str(), -1, pText, cLength);
            GlobalUnlock(hText);
            if (cWritten && EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, hText))
                hText = nullptr; // The clipboard owns the allocation.
        }
        if (hText)
            GlobalFree(hText);
    }
    CloseClipboard();
}
} // namespace

// The bound models stay at fixed addresses for the lifetime of the RmlUi context.
struct UiService::Documents final : Rml::EventListener
{
    explicit Documents(Coop::Posted<Ui::Intent>& aIntents) noexcept : m_intents(aIntents)
    {
        m_party.Visible = false;
        m_party.Opacity = 0.f;
    }
    ~Documents() override
    {
        if (m_initialized)
            Rml::Shutdown(); // Release documents and textures before the renderer.
    }
    NO_COPY_MOVE(Documents);

    [[nodiscard]] bool Create(IDXGISwapChain* apSwapChain) noexcept;
    void LoadDocuments() noexcept;
    void Reload() noexcept;
    [[nodiscard]] std::filesystem::file_time_type LastChange() const noexcept;
    void Render(const Ui::Snapshot& acShown, UiInput& aInput) noexcept;
    void UpdateParty(const Ui::Snapshot& acShown) noexcept;
    void UpdateChat(const Ui::Snapshot& acShown, const UiInput::Frame& acInput) noexcept;
    void UpdateDeath(const Ui::DeathPanel& acDeath) noexcept;
    void UpdateJoin(const Ui::Snapshot& acShown, std::span<const UiInput::Action> aActions) noexcept;
    void ResetPointer() noexcept;
    void PostPick(size_t aRow) noexcept;
    void ProcessEvent(Rml::Event& aEvent) override;

    Coop::Posted<Ui::Intent>& m_intents;
    UiSystem m_system;
    std::unique_ptr<UiRenderer> m_pRenderer;
    IDXGISwapChain* m_pSwapChain{};
    HWND m_window{};
    Rml::Context* m_pContext{};
    Rml::ElementDocument* m_pJoin{};
    bool m_initialized{}, m_chatLoaded{};
    Rml::String m_directory;
    std::filesystem::file_time_type m_lastChange;
    std::chrono::steady_clock::time_point m_nextCheck;

    Ui::PlayerColors m_playerColors;
    Ui::PartyActivity m_partyActivity;
    Ui::PartyModel m_party;
    Ui::ChatModel m_chat;
    Ui::JoinModel m_join;
    Ui::DeathModel m_death;
    uint64_t m_revision{};
    std::optional<Ui::Cursor> m_cursor;
    bool m_mouseDown{};
};

UiService::UiService() noexcept = default;
UiService::~UiService() noexcept = default;

void UiService::Publish(Ui::Snapshot aView)
{
    m_published.store(std::make_shared<const Ui::Snapshot>(std::move(aView)), std::memory_order_release);
}

std::vector<Ui::Intent> UiService::Drain()
{
    return m_intents.Drain();
}

bool UiService::TakeInput(std::span<const Ui::Button> aButtons) noexcept
{
    const auto cView = m_published.load(std::memory_order_acquire);
    return m_input.Take(aButtons, *cView, m_intents);
}

void UiService::Create(IDXGISwapChain* apSwapChain) noexcept
{
    if (m_pDocuments || !apSwapChain)
        return;
    auto pDocuments = std::make_unique<Documents>(m_intents);
    if (pDocuments->Create(apSwapChain))
        m_pDocuments = std::move(pDocuments);
}

void UiService::Render() noexcept
{
    if (!m_pDocuments)
        return;
    const auto cView = m_published.load(std::memory_order_acquire);
    m_pDocuments->Render(*cView, m_input);
}

void UiService::Reload() noexcept
{
    if (m_pDocuments)
        m_pDocuments->Reload();
}

bool UiService::Documents::Create(IDXGISwapChain* apSwapChain) noexcept
{
    ID3D11Device* pDevice = nullptr;
    ID3D11DeviceContext* pDeviceContext = nullptr;
    if (FAILED(apSwapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&pDevice))))
    {
        spdlog::error("UI: no D3D11 device");
        return false;
    }
    pDevice->GetImmediateContext(&pDeviceContext);
    m_pRenderer = std::make_unique<UiRenderer>(pDevice, pDeviceContext);
    pDeviceContext->Release();
    pDevice->Release();
    if (!m_pRenderer->IsReady())
    {
        spdlog::error("UI: the renderer could not be created; no in-game UI");
        return false;
    }

    m_pSwapChain = apSwapChain;
    m_directory = UiDirectory();
    Rml::SetSystemInterface(&m_system);
    Rml::SetRenderInterface(m_pRenderer.get());
    if (!Rml::Initialise())
    {
        spdlog::error("UI: RmlUi did not initialise");
        return false;
    }
    m_initialized = true;

    if (!Rml::LoadFontFace(m_directory + "/fonts/Oswald-Variable.ttf"))
        spdlog::error("UI: font not found in {}", m_directory);

    for (const char* pFont : {"LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf", "LiberationSans-BoldItalic.ttf"})
        if (!Rml::LoadFontFace(m_directory + "/fonts/" + pFont))
            spdlog::error("UI: font {} not found in {}", pFont, m_directory);

    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(apSwapChain->GetDesc(&desc)))
        return false;
    m_window = desc.OutputWindow;
    m_pContext = Rml::CreateContext("game", {int(desc.BufferDesc.Width), int(desc.BufferDesc.Height)});

    if (!m_pContext || !m_party.Bind(*m_pContext) || !m_chat.Bind(*m_pContext) || !m_join.Bind(*m_pContext) ||
        !m_death.Bind(*m_pContext))
    {
        spdlog::error("UI: data models did not bind");
        return false;
    }

    m_lastChange = LastChange();
    LoadDocuments();
    spdlog::info("UI: RmlUi {} ready, {}x{}, documents from {}", Rml::GetVersion(), desc.BufferDesc.Width,
                 desc.BufferDesc.Height, m_directory);
    return true;
}

void UiService::Documents::LoadDocuments() noexcept
{
    const auto load = [this](const char* acpFile) {
        auto* pDocument = m_pContext->LoadDocument(m_directory + "/" + acpFile);
        if (pDocument)
            pDocument->Show();
        else
            spdlog::error("UI: {}/{} did not load", m_directory, acpFile);
        return pDocument;
    };
    load("death.rml");
    load("party.rml");
    m_chatLoaded = load("chat.rml") != nullptr;
    m_pJoin = load("join.rml");
    if (m_pJoin)
        m_pJoin->AddEventListener(Rml::EventId::Click, this);
}

void UiService::Documents::Reload() noexcept
{
    ResetPointer();
    Rml::Factory::ClearStyleSheetCache();
    Rml::Factory::ClearTemplateCache();
    m_pContext->UnloadAllDocuments();
    m_pContext->Update(); // unloads them
    LoadDocuments();
    m_pContext->Update(); // The next input may hit the same cursor position.
}

std::filesystem::file_time_type UiService::Documents::LastChange() const noexcept
{
    std::error_code error;
    std::filesystem::file_time_type newest{};
    for (const auto& cEntry : std::filesystem::recursive_directory_iterator(m_directory, error))
        if (cEntry.is_regular_file(error))
            newest = std::max(newest, cEntry.last_write_time(error));
    return newest;
}

void UiService::Documents::Render(const Ui::Snapshot& acShown, UiInput& aInput) noexcept
{
    // Edited documents and styles show up by themselves.
    if (const auto cNow = std::chrono::steady_clock::now(); cNow >= m_nextCheck)
    {
        m_nextCheck = cNow + std::chrono::seconds(1);
        if (const auto cChange = LastChange(); cChange != m_lastChange)
        {
            m_lastChange = cChange;
            spdlog::info("UI: files changed, reloading");
            Reload();
        }
    }

    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(m_pSwapChain->GetDesc(&desc)))
        return;
    const Rml::Vector2i cSize{int(desc.BufferDesc.Width), int(desc.BufferDesc.Height)};
    if (cSize != m_pContext->GetDimensions())
        m_pContext->SetDimensions(cSize);
    // Laid out for 1080 lines: the same proportions at any resolution.
    m_pContext->SetDensityIndependentPixelRatio(float(cSize.y) / 1080.f);

    const auto cInput = aInput.Read(acShown, m_chatLoaded, m_pJoin != nullptr);
    UpdateParty(acShown);
    UpdateChat(acShown, cInput);
    UpdateJoin(acShown, cInput.actions);
    UpdateDeath(acShown.death);
    m_pContext->Update();

    m_pRenderer->BeginFrame(cSize.x, cSize.y);
    m_pContext->Render();
    m_pRenderer->EndFrame();
}

void UiService::Documents::UpdateParty(const Ui::Snapshot& acShown) noexcept
{
    Rml::Vector<Ui::Member> members;
    if (acShown.connected)
    {
        members.reserve(acShown.party.size());
        for (const auto& cPlayer : acShown.party)
        {
            const float cHealth = cPlayer.health >= 0.f ? std::min(cPlayer.health, 1.f) : -1.f;
            members.push_back({cPlayer.name, cPlayer.host, cPlayer.level, cHealth, m_playerColors.ForName(cPlayer.name)});
        }
        std::sort(members.begin(), members.end(), [](const Ui::Member& acLeft, const Ui::Member& acRight) {
            return acLeft.IsHost != acRight.IsHost ? acLeft.IsHost : acLeft.Name < acRight.Name;
        });
    }

    if (members != m_party.Members)
    {
        m_party.Members = std::move(members);
        m_party.Handle.DirtyVariable("members");
    }
    m_partyActivity.Update(m_party.Members, acShown.connected, acShown.hudVisible, std::chrono::steady_clock::now());
    if (m_party.Opacity != m_partyActivity.Opacity())
    {
        m_party.Opacity = m_partyActivity.Opacity();
        m_party.Visible = m_party.Opacity > 0.f;
        m_party.Handle.DirtyVariable("opacity");
        m_party.Handle.DirtyVariable("visible");
    }
}

void UiService::Documents::UpdateChat(const Ui::Snapshot& acShown, const UiInput::Frame& acInput) noexcept
{
    if (m_chat.Open != acInput.open)
    {
        m_chat.Open = acInput.open;
        m_chat.Handle.DirtyVariable("open");
    }
    if (m_chat.Draft != acInput.draft)
    {
        m_chat.Draft = acInput.draft;
        m_chat.Handle.DirtyVariable("draft");
    }

    Rml::Vector<Ui::ReceivedLine> received;
    const auto cCount = std::min(acShown.chat.size(), Ui::cChatLinesOpen);
    received.reserve(cCount);
    for (const auto& cEntry : std::span(acShown.chat).last(cCount))
    {
        Ui::ChatLine line{cEntry.name, cEntry.text, cEntry.system};
        line.Perished = cEntry.perished;
        if (!line.System)
            line.Color = m_playerColors.ForName(line.Name);
        received.push_back({std::move(line), cEntry.at});
    }
    auto shown = Ui::ShownChatLines(received, m_chat.Open, std::chrono::steady_clock::now());
    if (shown != m_chat.Lines)
    {
        m_chat.Lines = std::move(shown);
        m_chat.Handle.DirtyVariable("lines");
    }
}

void UiService::Documents::UpdateDeath(const Ui::DeathPanel& acDeath) noexcept
{
    if (m_death.Visible == acDeath.visible && m_death.Name == acDeath.name && m_death.Status == acDeath.status &&
        m_death.LeashSeconds == acDeath.leashSeconds)
        return;
    m_death.Visible = acDeath.visible;
    m_death.Name = acDeath.name;
    m_death.Status = acDeath.status;
    m_death.LeashSeconds = acDeath.leashSeconds;
    m_death.Handle.DirtyAllVariables();
}

void UiService::Documents::ResetPointer() noexcept
{
    if (m_cursor)
    {
        m_cursor.reset();
        m_pContext->ProcessMouseLeave();
    }
    // Finish any drag without clicking through to a replacement document or choice list.
    if (std::exchange(m_mouseDown, false))
        m_pContext->ProcessMouseButtonUp(0, 0);
}

void UiService::Documents::UpdateJoin(const Ui::Snapshot& acShown, std::span<const UiInput::Action> aActions) noexcept
{
    const auto& cPanel = acShown.join;
    const bool cSameRows = std::ranges::equal(
        cPanel.choices, m_join.Characters, [](const Ui::Choice& acChoice, const Ui::CharacterRow& acRow) {
            return acChoice.name == acRow.Name && acChoice.source == acRow.Source;
        });
    const bool cReplace = m_revision != acShown.revision || m_join.Visible != cPanel.visible ||
                          m_join.State != cPanel.state || !cSameRows;
    if (cReplace)
    {
        ResetPointer();
        m_revision = acShown.revision;
        m_join.Selected = 0;
        m_join.Characters.clear();
        m_join.Characters.reserve(cPanel.choices.size());
        for (const auto& cChoice : cPanel.choices)
            m_join.Characters.push_back({std::to_string(m_join.Characters.size() + 1), cChoice.name, cChoice.source});
    }
    if (cReplace || m_join.Reason != cPanel.reason || m_join.Message != cPanel.message ||
        m_join.Details != cPanel.details || m_join.Progress != cPanel.progress)
    {
        m_join.Visible = cPanel.visible;
        m_join.State = cPanel.state;
        m_join.Reason = cPanel.reason;
        m_join.Message = cPanel.message;
        m_join.Details = cPanel.details;
        m_join.Progress = cPanel.progress;
        m_join.Handle.DirtyAllVariables();
    }

    if (!m_pJoin || !cPanel.Buttons())
        return;
    if (cReplace)
        m_pContext->Update(); // Lay out the new buttons before hit testing.
    // A row scrolling under a stationary pointer must not take the keyboard highlight.
    if (!acShown.cursor)
        ResetPointer();
    else if (acShown.cursor != m_cursor)
    {
        m_cursor = acShown.cursor;
        m_pContext->ProcessMouseMove(m_cursor->x, m_cursor->y, 0);
    }
    if (cReplace)
        return; // The input belonged to the previous panel.

    for (const auto& cAction : aActions)
    {
        using enum UiInput::Action::Kind;
        switch (cAction.kind)
        {
        case MouseDown:
            if (m_cursor && !m_mouseDown)
            {
                m_mouseDown = true;
                m_pContext->ProcessMouseButtonDown(0, 0);
            }
            break;
        case MouseUp:
            if (m_mouseDown)
            {
                m_pContext->ProcessMouseButtonUp(0, 0);
                m_mouseDown = false;
            }
            break;
        case Move:
            m_join.Move(cAction.value);
            if (auto* pRow = m_pJoin->GetElementById(m_join.Highlighted()))
                pRow->ScrollIntoView(Rml::ScrollIntoViewOptions{Rml::ScrollAlignment::Nearest});
            break;
        case Pick:
            PostPick(static_cast<size_t>(cAction.value));
            break;
        case Enter:
            PostPick(static_cast<size_t>(m_join.Selected));
            break;
        case Back:
            m_intents.Post(Ui::Back{m_revision});
            break;
        }
    }
}

void UiService::Documents::PostPick(size_t aRow) noexcept
{
    if (aRow < m_join.Characters.size())
        m_intents.Post(Ui::PickCharacter{m_revision, aRow});
}

void UiService::Documents::ProcessEvent(Rml::Event& aEvent)
{
    if (!m_mouseDown || !m_cursor)
        return;
    for (const Rml::Element* pTarget = aEvent.GetTargetElement(); pTarget; pTarget = pTarget->GetParentNode())
    {
        const auto& cId = pTarget->GetId();
        if (cId.empty())
            continue;
        if (cId == "copy")
            CopyToClipboard(m_window, m_join.CopyText());
        else if (cId == "back" || cId == "back-out")
            m_intents.Post(Ui::Back{m_revision});
        else if (cId.starts_with("pick-"))
        {
            size_t row{};
            const auto* cpEnd = cId.data() + cId.size();
            const auto cParsed = std::from_chars(cId.data() + 5, cpEnd, row);
            if (cParsed.ec == std::errc{} && cParsed.ptr == cpEnd)
                PostPick(row);
        }
        return;
    }
}
