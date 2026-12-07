#include <Structs/ScriptValue.h>
#include <Wire/Serialization.h>

#include <Overloaded.h>

using Wire::Serialization;

void WriteValue(Wire::Buffer::Writer& aWriter, const ScriptValue& acValue) noexcept
{
    aWriter.WriteBits(acValue.index(), 8);
    std::visit(Overloaded{
                   [](std::monostate) {},
                   [&aWriter](int32_t aValue) { Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(aValue)); },
                   [&aWriter](float aValue) { Serialization::WriteFloat(aWriter, aValue); },
                   [&aWriter](bool aValue) { Serialization::WriteBool(aWriter, aValue); },
                   [&aWriter](const std::string& acValue) { Serialization::WriteString(aWriter, acValue); },
                   [&aWriter](const ScriptForm& acForm) {
                       Serialization::WriteVarInt(aWriter, acForm.SessionId);
                       Wire::Write(aWriter, acForm.Form);
                   },
               },
               acValue);
}

void ReadValue(Wire::Buffer::Reader& aReader, ScriptValue& aValue) noexcept
{
    uint64_t index = 0;
    aReader.ReadBits(index, 8);
    switch (index)
    {
    case 0: aValue = std::monostate{}; break;
    case 1: aValue = static_cast<int32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF); break;
    case 2: aValue = Serialization::ReadFloat(aReader); break;
    case 3: aValue = Serialization::ReadBool(aReader); break;
    case 4: aValue = Serialization::ReadString(aReader); break;
    case 5:
    {
        ScriptForm form;
        form.SessionId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        Wire::Read(aReader, form.Form);
        aValue = form;
        break;
    }
    default:
        aValue = std::monostate{};
        aReader.Fail();
    }
}
