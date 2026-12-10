// Loot property loaders and lookups declared in LootProps.h. The bar and vendor mission offer
// builders are in MissionVendorOffers.cpp.
//
// Retail: Content.dll.

#include "LootProps.h"
#include "Core/StaticIDs.h"   // the unit's static IDs
#include "Core/DefaultID.h"   // the unit's static CreateID("default")
#include "Common/INIReader.h"

#include <vector>

// Helpers local to this file.
namespace
{
    // The [mLootProps] records.
    std::vector<FLootProps> g_LootProps;

    unsigned int const ID_DEFAULT_COMMODITY = CreateID("default_commodity");
    unsigned int const ID_DEFAULT_EQUIPMENT = CreateID("default_equipment");

    // The [PhantomLoot] records.
    std::vector<PhantomLoot> g_PhantomLoots;

    // Shared body of FindDefaultCommodityLootProps / FindDefaultEquipmentLootProps /
    // FindLootProps: linear scan.
    FLootProps* FindLootPropsByID(unsigned int id)
    {
        for (int index = 0; index < (int)g_LootProps.size(); ++index)
        {
            if (g_LootProps[index].Nickname.ID == id)
                return &g_LootProps[index];
        }
        return nullptr;
    }
} // namespace

// Retail: 0x06f04cb0
void __cdecl LoadLootProps(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("mLootProps"))
            continue;

        FLootProps record;
        record.Nickname.Clear();
        record.DropChance = 0.0f;
        record.MinWorth = 0;
        record.WorthPerUnit = 0;
        record.BonusCount = 0;
        record.MaxCandidates = 0;
        record.MaxDrops = 0;

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                record.Nickname.ID = CreateID(reader->GetValueString());
            }
            else if (reader->IsValue("drop_properties"))
            {
                record.DropChance = reader->GetValueFloat(0) * 0.01f;
                record.MinWorth = reader->GetValueInt(1);
                record.WorthPerUnit = reader->GetValueInt(2);
                record.BonusCount = reader->GetValueInt(3);
                record.MaxCandidates = reader->GetValueInt(4);
                record.MaxDrops = reader->GetValueInt(5);
            }
        }

        g_LootProps.push_back(record);
    }
}

// Retail: 0x06f050e0
void __cdecl LoadPhantomLoot(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("PhantomLoot"))
            continue;

        PhantomLoot record;
        record.Nickname.Clear();
        record.ToughnessMin = 0;
        record.ToughnessMax = 0;
        record.PercentChance = 0.0f;
        record.NumToDropMin = 0;
        record.NumToDropMax = 0;

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                record.Nickname.ID = CreateID(reader->GetValueString());
            }
            else if (reader->IsValue("toughness_range"))
            {
                record.ToughnessMin = reader->GetValueInt(0);
                record.ToughnessMax = reader->GetValueInt(1);
                if (record.ToughnessMax == -1)
                    record.ToughnessMax = 0x7fffffff;
            }
            else if (reader->IsValue("percent_chance"))
            {
                record.PercentChance = reader->GetValueFloat(0) * 0.01f;
            }
            else if (reader->IsValue("num_to_drop"))
            {
                record.NumToDropMin = reader->GetValueInt(0);
                record.NumToDropMax = reader->GetValueInt(1);
            }
        }

        g_PhantomLoots.push_back(record);
    }
}

// Retail: 0x06f05000
FLootProps* __cdecl FindDefaultCommodityLootProps()
{
    return FindLootPropsByID(ID_DEFAULT_COMMODITY);
}

// Retail: 0x06f05030
FLootProps* __cdecl FindDefaultEquipmentLootProps()
{
    return FindLootPropsByID(ID_DEFAULT_EQUIPMENT);
}

// Retail: 0x06f05060
FLootProps* __cdecl FindLootProps(unsigned int const* nickname)
{
    return FindLootPropsByID(*nickname);
}

// Retail: 0x06f05440
void __cdecl CollectPhantomLoot(int const* toughness, std::vector<PhantomLoot const*>* out)
{
    for (std::vector<PhantomLoot>::const_iterator it = g_PhantomLoots.begin();
         it != g_PhantomLoots.end(); ++it)
    {
        if (it->ToughnessMin > *toughness || it->ToughnessMax < *toughness)
            continue;
        out->insert(out->end(), 1, &*it);
    }
}
