#include <Structs/PlayerRecord.h>
#include <Wire/Serialization.h>

using Wire::Serialization;

namespace
{
void WriteIds(Wire::Buffer::Writer& aWriter, const std::vector<GameId>& acIds) noexcept
{
    Serialization::WriteVarInt(aWriter, acIds.size());
    for (const GameId& cId : acIds)
        cId.Serialize(aWriter);
}

// A blob past WriteString's 64 KB: its full size first.
void WriteBlob(Wire::Buffer::Writer& aWriter, const std::string& acData) noexcept
{
    Serialization::WriteVarInt(aWriter, acData.size());
    aWriter.WriteBytes(std::span(reinterpret_cast<const uint8_t*>(acData.data()), acData.size()));
}

std::string ReadBlob(Wire::Buffer::Reader& aReader) noexcept
{
    std::string data(Serialization::ReadCount(aReader, 0xFFFFFF), '\0');
    aReader.ReadBytes(std::span(reinterpret_cast<uint8_t*>(data.data()), data.size()));
    return data;
}

std::vector<GameId> ReadIds(Wire::Buffer::Reader& aReader) noexcept
{
    std::vector<GameId> ids(Serialization::ReadCount(aReader, 0xFFFF));
    for (GameId& id : ids)
        id.Deserialize(aReader);
    return ids;
}
} // namespace

bool PlayerRecord::operator==(const PlayerRecord& acRhs) const noexcept
{
    return Account == acRhs.Account && Name == acRhs.Name && Level == acRhs.Level && Base == acRhs.Base && BaseFlags == acRhs.BaseFlags &&
           FaceTints == acRhs.FaceTints && Weight == acRhs.Weight && LevelExperience == acRhs.LevelExperience && LevelThreshold == acRhs.LevelThreshold &&
           Skills == acRhs.Skills && PerkPoints == acRhs.PerkPoints && Perks == acRhs.Perks && Spells == acRhs.Spells && Values == acRhs.Values &&
           Items == acRhs.Items && Extras == acRhs.Extras && Cell == acRhs.Cell && WorldSpace == acRhs.WorldSpace && Position == acRhs.Position &&
           Words == acRhs.Words && PermanentValues == acRhs.PermanentValues && Knowledge == acRhs.Knowledge &&
           Recipes == acRhs.Recipes && Own == acRhs.Own &&
           CharacterId == acRhs.CharacterId && LastWorld == acRhs.LastWorld && WornParty == acRhs.WornParty;
}

void PlayerRecord::Serialize(Wire::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteString(aWriter, Account);
    Serialization::WriteString(aWriter, Name);
    Serialization::WriteVarInt(aWriter, Level);

    Serialization::WriteString(aWriter, Base);
    Serialization::WriteVarInt(aWriter, BaseFlags);
    FaceTints.Serialize(aWriter);
    Serialization::WriteFloat(aWriter, Weight);

    Serialization::WriteFloat(aWriter, LevelExperience);
    Serialization::WriteFloat(aWriter, LevelThreshold);
    for (const Skill& cSkill : Skills)
    {
        Serialization::WriteFloat(aWriter, cSkill.Level);
        Serialization::WriteFloat(aWriter, cSkill.Experience);
        Serialization::WriteFloat(aWriter, cSkill.Threshold);
        Serialization::WriteVarInt(aWriter, cSkill.Legendary);
    }
    Serialization::WriteVarInt(aWriter, PerkPoints);
    Serialization::WriteVarInt(aWriter, Perks.size());
    for (const Perk& cPerk : Perks)
    {
        cPerk.Id.Serialize(aWriter);
        Serialization::WriteVarInt(aWriter, cPerk.Rank);
    }
    WriteIds(aWriter, Spells);
    Serialization::WriteVarInt(aWriter, Values.size());
    for (const Value& cValue : Values)
    {
        Serialization::WriteVarInt(aWriter, cValue.Index);
        Serialization::WriteFloat(aWriter, cValue.Base);
    }

    Items.Serialize(aWriter);

    Serialization::WriteVarInt(aWriter, Extras.size());
    for (const auto& [cName, cData] : Extras)
    {
        Serialization::WriteString(aWriter, cName);
        WriteBlob(aWriter, cData);
    }

    Cell.Serialize(aWriter);
    WorldSpace.Serialize(aWriter);
    for (const float cValue : Position)
        Serialization::WriteFloat(aWriter, cValue);
    WriteIds(aWriter, Words);
    Serialization::WriteVarInt(aWriter, PermanentValues.size());
    for (const Value& cValue : PermanentValues)
    {
        Serialization::WriteVarInt(aWriter, cValue.Index);
        Serialization::WriteFloat(aWriter, cValue.Base);
    }
    Serialization::WriteVarInt(aWriter, Knowledge.Present ? 1 : 0);
    if (Knowledge.Present)
    {
        Serialization::WriteVarInt(aWriter, Knowledge.Ingredients.size());
        for (const auto& cIngredient : Knowledge.Ingredients)
        {
            cIngredient.Id.Serialize(aWriter);
            Serialization::WriteVarInt(aWriter, cIngredient.Effects);
            Serialization::WriteVarInt(aWriter, cIngredient.Uses);
        }
        WriteIds(aWriter, Knowledge.Enchantments);
    }
    Serialization::WriteVarInt(aWriter, Recipes.size());
    for (const Recipe& cRecipe : Recipes)
        cRecipe.Serialize(aWriter);
    Own.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, CharacterId);
    Serialization::WriteString(aWriter, LastWorld);
    Serialization::WriteVarInt(aWriter, WornParty.size());
    for (const Worn& cWorn : WornParty)
    {
        cWorn.Base.Serialize(aWriter);
        Serialization::WriteString(aWriter, cWorn.Name);
        Serialization::WriteBool(aWriter, cWorn.Left);
    }
}

void PlayerRecord::Deserialize(Wire::Buffer::Reader& aReader, bool aItemOwners) noexcept
{
    Account = Serialization::ReadString(aReader);
    Name = Serialization::ReadString(aReader);
    Level = Serialization::ReadVarInt(aReader) & 0xFFFF;

    Base = Serialization::ReadString(aReader);
    BaseFlags = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    FaceTints = {};
    FaceTints.Deserialize(aReader);
    Weight = Serialization::ReadFloat(aReader);

    LevelExperience = Serialization::ReadFloat(aReader);
    LevelThreshold = Serialization::ReadFloat(aReader);
    for (Skill& skill : Skills)
    {
        skill.Level = Serialization::ReadFloat(aReader);
        skill.Experience = Serialization::ReadFloat(aReader);
        skill.Threshold = Serialization::ReadFloat(aReader);
        skill.Legendary = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    }
    PerkPoints = Serialization::ReadVarInt(aReader) & 0xFF;
    Perks.resize(Serialization::ReadCount(aReader, 0xFFFF));
    for (Perk& perk : Perks)
    {
        perk.Id.Deserialize(aReader);
        perk.Rank = Serialization::ReadVarInt(aReader) & 0xFF;
    }
    Spells = ReadIds(aReader);
    Values.resize(Serialization::ReadCount(aReader, 0xFF));
    for (Value& value : Values)
    {
        value.Index = Serialization::ReadVarInt(aReader) & 0xFF;
        value.Base = Serialization::ReadFloat(aReader);
    }

    Items = {};
    Items.Deserialize(aReader, aItemOwners);

    Extras.clear();
    const uint64_t cExtras = Serialization::ReadCount(aReader, 0xFF);
    for (uint64_t i = 0; i < cExtras; ++i)
    {
        std::string name = Serialization::ReadString(aReader);
        Extras[std::move(name)] = ReadBlob(aReader);
    }

    Cell.Deserialize(aReader);
    WorldSpace.Deserialize(aReader);
    for (float& value : Position)
        value = Serialization::ReadFloat(aReader);
    Words.clear();
    if (!aReader.Eof())
        Words = ReadIds(aReader);
    PermanentValues.clear();
    if (!aReader.Eof())
    {
        PermanentValues.resize(Serialization::ReadCount(aReader, 0xFF));
        for (Value& value : PermanentValues)
        {
            value.Index = Serialization::ReadVarInt(aReader) & 0xFF;
            value.Base = Serialization::ReadFloat(aReader);
        }
    }
    Knowledge = {};
    if (!aReader.Eof() && Serialization::ReadVarInt(aReader) == 1)
    {
        Knowledge.Present = true;
        Knowledge.Ingredients.resize(Serialization::ReadCount(aReader, 0xFFFF));
        for (auto& ingredient : Knowledge.Ingredients)
        {
            ingredient.Id.Deserialize(aReader);
            ingredient.Effects = Serialization::ReadVarInt(aReader) & 0xF;
            ingredient.Uses = Serialization::ReadVarInt(aReader) & 0xFFFF;
        }
        Knowledge.Enchantments = ReadIds(aReader);
    }
    Recipes.clear();
    if (!aReader.Eof())
    {
        Recipes.resize(Serialization::ReadCount(aReader, 0xFFFF));
        for (Recipe& recipe : Recipes)
            recipe.Deserialize(aReader);
    }
    Own = {};
    if (!aReader.Eof())
        Own.Deserialize(aReader);
    CharacterId = 0;
    LastWorld.clear();
    WornParty.clear();
    if (aReader.Eof())
        return;
    CharacterId = Serialization::ReadVarInt(aReader);
    LastWorld = Serialization::ReadString(aReader);
    WornParty.resize(Serialization::ReadCount(aReader, 0xFF));
    for (Worn& worn : WornParty)
    {
        worn.Base.Deserialize(aReader);
        worn.Name = Serialization::ReadString(aReader);
        worn.Left = Serialization::ReadBool(aReader);
    }
}
