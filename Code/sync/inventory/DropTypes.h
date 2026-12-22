#pragma once
#include <algorithm>
#include <inventory/InventoryTypes.h>
#include <map>
#include <optional>
#include <set>

namespace Coop
{
// Which party object each dropped reference is. The caller holds the lock.
struct DropNames
{
    // A player put it down. It has no object until the host's receipt.
    [[nodiscard]] bool Capture(NativeDrop aRef)
    {
        // A single drop can return through both 19689 and 40454.
        if (Object(aRef) == SubjectId{})
            return false;
        EvictForm(aRef);
        Return(aRef);
        m_names.emplace(aRef, SubjectId{});
        return true;
    }

    // Out of a bag, so the object it was before its pickup is gone. A quest can keep the reference.
    void Return(NativeDrop aRef)
    {
        m_names.erase(aRef);
        m_image.erase(aRef);
    }

    // An own drop takes its receipt. Any other reference must be new, or named by the image.
    [[nodiscard]] bool Bind(NativeDrop aRef, SubjectId aObject, bool aPending)
    {
        const auto it = m_names.find(aRef);
        if (aPending ? it == m_names.end() || it->second != SubjectId{} : it != m_names.end() && !m_image.erase(aRef))
            return false;
        EvictForm(aRef);
        m_names.insert_or_assign(aRef, aObject);
        return true;
    }

    [[nodiscard]] bool NameImage(NativeDrop aRef, SubjectId aObject)
    {
        return m_names.emplace(aRef, aObject).second && m_image.insert(aRef).second;
    }

    [[nodiscard]] std::optional<SubjectId> Object(NativeDrop aRef) const
    {
        const auto it = m_names.find(aRef);
        return it == m_names.end() ? std::nullopt : std::optional{it->second};
    }

    [[nodiscard]] std::optional<NativeDrop> Reference(SubjectId aObject) const
    {
        const auto it = std::ranges::find(m_names, aObject, [](const auto& aRow) { return aRow.second; });
        return it == m_names.end() ? std::nullopt : std::optional{it->first};
    }

    void Release(NativeDrop aRef)
    {
        if (const auto it = m_names.find(aRef); it != m_names.end() && it->second == SubjectId{})
            m_names.erase(it);
    }

  private:
    // 13739/13740 can reuse a deleted created form number under a new handle. Only the new handle is live.
    void EvictForm(NativeDrop aRef)
    {
        if (!aRef.form)
            return;
        std::erase_if(m_names, [&](const auto& aRow) { return aRow.first.form == aRef.form && aRow.first != aRef; });
        std::erase_if(m_image, [&](const NativeDrop& aOld) { return aOld.form == aRef.form && aOld != aRef; });
    }

    std::map<NativeDrop, SubjectId> m_names;
    std::set<NativeDrop> m_image; // Named by NameImage: a drop's own binding replaces these.
};
} // namespace Coop
