#pragma once
#include <core/CellPort.h>

namespace Coop::Native
{
class Cells final : public CellPort
{
  public:
    explicit Cells(bool (*aCanAct)()) : m_canAct(aCanAct)
    {
    }
    [[nodiscard]] std::optional<uint32_t> Space(SubjectId aCell) const override;

  private:
    bool (*m_canAct)();
};
} // namespace Coop::Native
