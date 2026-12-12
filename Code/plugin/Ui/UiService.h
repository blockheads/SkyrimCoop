#pragma once

#include <NoCopyMove.h>
#include <Ui/UiInput.h>
#include <Ui/UiSnapshot.h>
#include <atomic>
#include <core/Posted.h>
#include <memory>
#include <span>
#include <vector>

struct IDXGISwapChain; // NOLINT(cppcoreguidelines-virtual-class-destructor): a COM interface, as Windows declares it

// One UI per plugin. Stop input and drawing before destroying it.
struct UiService
{
    UiService() noexcept;
    ~UiService() noexcept;
    NO_COPY_MOVE(UiService);

    // Serial plugin update. Publish replaces the entire view. Drain takes each intent once.
    void Publish(Ui::Snapshot aView);
    [[nodiscard]] std::vector<Ui::Intent> Drain();

    // One input chain, including empty spans. True consumes the whole chain.
    [[nodiscard]] bool TakeInput(std::span<const Ui::Button> aButtons) noexcept;

    // Serialized draw callbacks, including loading frames. Only these touch RmlUi and D3D.
    void Create(IDXGISwapChain* apSwapChain) noexcept;
    void Render() noexcept;
    void Reload() noexcept;

  private:
    struct Documents;
    std::atomic<std::shared_ptr<const Ui::Snapshot>> m_published{std::make_shared<const Ui::Snapshot>()};
    Coop::Posted<Ui::Intent> m_intents;
    UiInput m_input;
    std::unique_ptr<Documents> m_pDocuments;
};
