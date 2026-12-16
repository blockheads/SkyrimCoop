#include <Ui/UiRenderer.h>
#include <Ui/UiService.h>

#include <RmlUi/Core.h>
#include <ui_models/PartyActivity.h>
#include <ui_models/UiModels.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <d3d11.h>
#include <filesystem>
#include <iterator>
#include <spdlog/spdlog.h>
#include <utility>
#if COOP_TEST_HARNESS
#include <Ui/LayoutObserver.h>
#endif

namespace
{
// The text a key types with the player's keyboard layout and shift (as skymp's InputConverter).
std::string TypedText(uint32_t aScanCode, bool aShift) noexcept
{
    const HKL cLayout = GetKeyboardLayout(0);
    const UINT cVirtualKey = MapVirtualKeyExW(aScanCode, MAPVK_VSC_TO_VK_EX, cLayout);
    BYTE state[256]{};
    if (aShift)
        state[VK_SHIFT] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1)
        state[VK_CAPITAL] = 0x01;
    wchar_t typed[8]{};
    const int cCount = ToUnicodeEx(cVirtualKey, aScanCode, state, typed, int(std::size(typed)), 0, cLayout);
    if (cCount <= 0 || typed[0] < 0x20)
        return {};
    char utf8[32]{};
    const int cBytes = WideCharToMultiByte(CP_UTF8, 0, typed, cCount, utf8, int(sizeof(utf8)), nullptr, nullptr);
    return std::string(utf8, static_cast<size_t>(std::max(cBytes, 0)));
}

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
    explicit Documents(UiService& aService) noexcept : m_service(aService)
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

    [[nodiscard]] bool Create(IDXGISwapChain& aSwapChain, const DXGI_SWAP_CHAIN_DESC& acDesc) noexcept;
    void LoadDocuments() noexcept;
    void Reload() noexcept;
    [[nodiscard]] std::filesystem::file_time_type LastChange() const noexcept;
    void Render(const Ui::Snapshot& acShown, Rml::Vector2i aSize) noexcept;
    void UpdateParty(const Ui::Snapshot& acShown) noexcept;
    void UpdateChat(const Ui::Snapshot& acShown, const UiInput::Frame& acInput) noexcept;
    void UpdateDeath(const Ui::DeathPanel& acDeath) noexcept;
    void UpdateJoin(const Ui::Snapshot& acShown, std::span<const UiInput::Action> aActions) noexcept;
    void ResetPointer() noexcept;
    void PostPick(size_t aRow) noexcept;
    void ProcessEvent(Rml::Event& aEvent) override;

    UiService& m_service;
    UiSystem m_system;
    std::unique_ptr<UiRenderer> m_pRenderer;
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
    // Clipboard operations can send window messages. Never issue them from a draw.
    for (const auto& cCopy : m_copies.Drain())
        if (IsWindow(cCopy.window))
            CopyToClipboard(cCopy.window, cCopy.text);
    return m_intents.Drain();
}

UiService::Input UiService::TakeInput(std::span<const Ui::Button> aButtons) noexcept
{
    const auto cView = m_published.load(std::memory_order_acquire);
    std::vector<Ui::Intent> intents;
    const bool cTaken = m_input.Take(aButtons, *cView, intents, TypedText);
    // The input lock is released before taking the post queue's lock.
    for (auto& intent : intents)
        m_intents.Post(std::move(intent));
    return {cTaken, cView->guardGuest};
}

void UiService::Attach(IDXGISwapChain* apSwapChain) noexcept
{
    std::shared_ptr<IDXGISwapChain> chain;
    if (apSwapChain)
    {
        apSwapChain->AddRef();
        chain = {apSwapChain, [](IDXGISwapChain* apChain) { apChain->Release(); }};
    }
    m_attached.store(std::move(chain));
}

void UiService::Render() noexcept
{
    const auto cChain = m_attached.load();
    if (cChain != m_rendered)
    {
        m_input.Reset();
        m_pDocuments.reset();
        m_rendered.reset();
    }
    if (!cChain)
        return;
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(cChain->GetDesc(&desc)) || !desc.BufferDesc.Width || !desc.BufferDesc.Height ||
        desc.BufferDesc.Width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        desc.BufferDesc.Height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
    {
        m_input.Reset();
        if (m_pDocuments)
            m_pDocuments->ResetPointer();
        return;
    }
    if (!m_rendered)
    {
        // One initialization attempt per device, even if RmlUi or shader creation fails.
        m_rendered = cChain;
        auto pDocuments = std::make_unique<Documents>(*this);
        if (pDocuments->Create(*cChain, desc))
            m_pDocuments = std::move(pDocuments);
    }
    if (m_pDocuments)
    {
        const auto cView = m_published.load(std::memory_order_acquire);
        m_pDocuments->Render(*cView, {int(desc.BufferDesc.Width), int(desc.BufferDesc.Height)});
    }
}

bool UiService::Documents::Create(IDXGISwapChain& aSwapChain, const DXGI_SWAP_CHAIN_DESC& acDesc) noexcept
{
    ID3D11Device* pDevice = nullptr;
    ID3D11DeviceContext* pDeviceContext = nullptr;
    if (FAILED(aSwapChain.GetDevice(IID_PPV_ARGS(&pDevice))) || !pDevice)
    {
        spdlog::error("UI: no D3D11 device");
        return false;
    }
    pDevice->GetImmediateContext(&pDeviceContext);
    if (!pDeviceContext)
    {
        pDevice->Release();
        return false;
    }
    m_pRenderer = std::make_unique<UiRenderer>(pDevice, pDeviceContext);
    pDeviceContext->Release();
    pDevice->Release();
    if (!m_pRenderer->IsReady())
    {
        spdlog::error("UI: the renderer could not be created; no in-game UI");
        return false;
    }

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

    m_window = acDesc.OutputWindow;
    m_pContext = Rml::CreateContext("game", {int(acDesc.BufferDesc.Width), int(acDesc.BufferDesc.Height)});

    if (!m_pContext || !m_party.Bind(*m_pContext) || !m_chat.Bind(*m_pContext) || !m_join.Bind(*m_pContext) ||
        !m_death.Bind(*m_pContext))
    {
        spdlog::error("UI: data models did not bind");
        return false;
    }

    m_lastChange = LastChange();
    LoadDocuments();
    spdlog::info("UI: RmlUi {} ready, {}x{}, documents from {}", Rml::GetVersion(), acDesc.BufferDesc.Width,
                 acDesc.BufferDesc.Height, m_directory);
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
    auto newest = std::filesystem::file_time_type::min();
    std::filesystem::recursive_directory_iterator entry(m_directory, error);
    while (!error && entry != std::filesystem::recursive_directory_iterator{})
    {
        if (entry->is_regular_file(error))
            newest = std::max(newest, entry->last_write_time(error));
        if (!error)
            entry.increment(error);
    }
    return error ? m_lastChange : newest;
}

void UiService::Documents::Render(const Ui::Snapshot& acShown, Rml::Vector2i aSize) noexcept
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

    if (aSize != m_pContext->GetDimensions())
        m_pContext->SetDimensions(aSize);
    // Laid out for 1080 lines: the same proportions at any resolution.
    m_pContext->SetDensityIndependentPixelRatio(float(aSize.y) / 1080.f);

    const auto cInput = m_service.m_input.Read(acShown, m_chatLoaded, m_pJoin != nullptr);
    UpdateParty(acShown);
    UpdateChat(acShown, cInput);
    UpdateJoin(acShown, cInput.actions);
    UpdateDeath(acShown.content.death);
    m_pContext->Update();
#if COOP_TEST_HARNESS
    if (const auto observe = Ui::g_layoutObserver.load())
        observe(*m_pContext);
#endif

    m_pRenderer->BeginFrame(aSize.x, aSize.y);
    m_pContext->Render();
    m_pRenderer->EndFrame();
}

void UiService::Documents::UpdateParty(const Ui::Snapshot& acShown) noexcept
{
    Rml::Vector<Ui::Member> members;
    if (acShown.content.connected)
    {
        members.reserve(acShown.content.party.size());
        for (const auto& cPlayer : acShown.content.party)
        {
            const float cHealth = cPlayer.health >= 0.f ? std::min(cPlayer.health, 1.f) : -1.f;
            members.push_back(
                {cPlayer.name, cPlayer.host, cPlayer.level, cHealth, m_playerColors.ForName(cPlayer.name)});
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
    m_partyActivity.Update(m_party.Members, acShown.content.connected, acShown.hudVisible,
                           std::chrono::steady_clock::now());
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
    const auto cCount = std::min(acShown.content.chat.size(), Ui::cChatLinesOpen);
    received.reserve(cCount);
    for (const auto& cEntry : std::span(acShown.content.chat).last(cCount))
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
    const bool cSameRows = std::ranges::equal(cPanel.choices, m_join.Characters,
                                              [](const Ui::Choice& acChoice, const Ui::CharacterRow& acRow) {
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
        return ResetPointer();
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
            m_service.m_intents.Post(Ui::Back{m_revision});
            break;
        }
    }
}

void UiService::Documents::PostPick(size_t aRow) noexcept
{
    if (aRow < m_join.Characters.size())
        m_service.m_intents.Post(Ui::PickCharacter{m_revision, aRow});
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
            m_service.m_copies.Post({m_window, m_join.CopyText()});
        else if (cId == "back" || cId == "back-out")
            m_service.m_intents.Post(Ui::Back{m_revision});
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
