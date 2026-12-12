#pragma once
#include <Misc/BSScript.h>
#include <optional>

namespace Coop::Native
{
// Borrow values only for the current native call. Skyrim can put the frame on a different stack page.
class ScriptArguments
{
  public:
    ScriptArguments(BSScript::StackFrame& aFrame, uint32_t aCount) : m_frame(aFrame), m_count(aCount)
    {
    }

    [[nodiscard]] BSScript::Variable* Argument(uint32_t aIndex)
    {
        if (aIndex >= m_count)
            return nullptr;
        if (!m_page)
            m_page = m_frame.GetPageForFrame();
        return m_frame.GetStackFrameVariable(aIndex, *m_page);
    }

    bool Flag(uint32_t aIndex)
    {
        const auto* value = Argument(aIndex);
        return value && value->type == BSScript::Variable::kBoolean && value->data.b;
    }
    uint32_t Number(uint32_t aIndex)
    {
        const auto* value = Argument(aIndex);
        return value && value->type == BSScript::Variable::kInteger ? static_cast<uint32_t>(value->data.i) : 0;
    }
    float Scalar(uint32_t aIndex)
    {
        const auto* value = Argument(aIndex);
        return value && value->type == BSScript::Variable::kFloat ? value->data.f : 0.f;
    }
    const char* Text(uint32_t aIndex = 0)
    {
        const auto* value = Argument(aIndex);
        return value && value->type == BSScript::Variable::kString && value->data.s ? value->data.s : "";
    }
    uint32_t FirstForm()
    {
        const auto* value = Argument(0);
        auto* object = value ? value->GetObject() : nullptr;
        const auto handle = object ? object->GetHandle() : 0;
        return BSScript::IsFormHandle(handle) ? BSScript::FormIdOfHandle(handle) : 0;
    }

  protected:
    BSScript::StackFrame& m_frame;
    uint32_t m_count;

  private:
    std::optional<uint32_t> m_page;
};
} // namespace Coop::Native
