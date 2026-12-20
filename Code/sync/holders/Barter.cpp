#include <Messages/HolderMessages.h>
#include <holders/Holders.h>
#include <holders/rules/Barter.h>
#include <holders/rules/Transfer.h>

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

bool Holders::Visible(HolderId aId, const CopyView& aView) const
{
    return (m_chest && m_chest->id == aId) || ShowContents(aId, m_open, aView, m_took) || m_rolled.contains(aId);
}

void Holders::ShopNotice(const NotifyMessage& aNotice, const CopyView& aView)
{
    if (const auto* result = MessageAs<NotifyBarter>(aNotice))
    {
        // Closing the menu after a press does not take away the owner's earned experience.
        const auto award = m_speech.extract(result->press);
        if (result->refusal && (award || result->press == m_opening))
            m_shopRefusal = result->refusal;
        else if (award && award.mapped() > 0)
            m_earned.push_back(award.mapped());
        return;
    }
    const auto* menu = MessageAs<NotifyShop>(aNotice);
    if (!menu || !m_opening || menu->opening != m_opening || !m_open)
        return;
    const auto& stock = menu->stock;
    if (stock.revision < m_revision)
        return;
    if (!ValidShop(stock) || stock.merchant != m_open->id)
    {
        CloseShop();
        m_shopRefusal = Reason::Gone;
        return;
    }
    m_revision = stock.revision;
    if (aView.here == aView.host)
        return;
    const auto merchant = LocalTarget(stock.merchant, aView);
    if (!merchant || merchant->copy != m_open->copy)
        return;
    const auto show = [&](HolderId aId, const Bag& aBag) {
        auto& row = m_replicas[aId];
        if (row.contents.revision <= stock.revision)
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
