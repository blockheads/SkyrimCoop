#include <Messages/HolderMessages.h>
#include <holders/Holders.h>
#include <holders/rules/Menu.h>

namespace Coop
{
void Holders::CloseShop()
{
    if (m_chest)
        m_replicas.erase(m_chest->id);
    m_chest.reset();
    m_opening = 0;
    m_revision = {};
}

void Holders::ShopNotice(const NotifyMessage& aNotice, const CopyView& aView)
{
    if (const auto* result = MessageAs<NotifyBarter>(aNotice))
    {
        // Closing the menu after a press does not take away the owner's earned experience.
        const auto award = m_speech.extract(result->press);
        const auto reply = ResolveTrade(*result, m_opening, award ? std::optional{award.mapped()} : std::nullopt);
        if (reply.refusal)
            m_shopRefusal = reply.refusal;
        if (reply.speech)
            m_earned.push_back(*reply.speech);
        return;
    }
    const auto* menu = MessageAs<NotifyShop>(aNotice);
    if (!menu)
        return;
    const auto& stock = menu->stock;
    switch (ReceiveShop(*menu, m_opening, m_open, m_revision, aView))
    {
    case ShopStep::Ignore:
        return;
    case ShopStep::Close:
        CloseShop();
        m_shopRefusal = Reason::Gone;
        return;
    case ShopStep::Revise:
        m_revision = stock.revision;
        return;
    case ShopStep::Show:
        m_revision = stock.revision;
        break;
    }
    const auto show = [&](HolderId aId, const Bag& aBag) {
        auto& row = m_replicas[aId];
        if (AcceptList(row.contents.revision, stock.revision))
        {
            row.contents = {aId, stock.revision, aBag};
            row.dirty = true;
        }
    };
    show(stock.merchant, stock.carried);
    if (stock.chest)
    {
        m_chest = HolderTarget{{SubjectId{stock.chest}}, stock.chest};
        show(m_chest->id, stock.stored);
    }
}
} // namespace Coop
