#pragma once

#include <NoCopyMove.h>
#include <Ui/UiInput.h>
#include <Ui/UiSnapshot.h>
#include <atomic>
#include <core/Posted.h>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include <windows.h>

namespace Rml
{
class Context;
}

struct IDXGISwapChain; // NOLINT(cppcoreguidelines-virtual-class-destructor): a COM interface, as Windows declares it

// One UI per plugin. Stop input and drawing before destroying it.
struct UiService
{
    UiService() noexcept;
    ~UiService() noexcept;
    NO_COPY_MOVE(UiService);

#if COOP_TEST_HARNESS
    // Only the render thread may inspect the live document after layout.
    using LayoutObserver = void (*)(Rml::Context&);
    static inline std::atomic<LayoutObserver> observer{};
#endif

    // Serial plugin update. Publish replaces the entire view. Drain takes each intent once.
    void Publish(Ui::Snapshot aView);
    [[nodiscard]] std::vector<Ui::Intent> Drain();

    // One input chain, including empty spans. True consumes the whole chain.
    [[nodiscard]] bool TakeInput(std::span<const Ui::Button> aButtons) noexcept;

    // Pin a borrowed swap chain. Only the serialized draws initialize and use RmlUi.
    void Attach(IDXGISwapChain* apSwapChain) noexcept;
    void Render() noexcept;

  private:
    struct ClipboardCopy
    {
        HWND window;
        std::string text;
    };
    struct Documents;
    std::atomic<std::shared_ptr<const Ui::Snapshot>> m_published{std::make_shared<const Ui::Snapshot>()};
    Coop::Posted<Ui::Intent> m_intents;
    Coop::Posted<ClipboardCopy> m_copies;
    UiInput m_input;
    std::atomic<std::shared_ptr<IDXGISwapChain>> m_attached;
    std::shared_ptr<IDXGISwapChain> m_rendered;
    std::unique_ptr<Documents> m_pDocuments;
};
