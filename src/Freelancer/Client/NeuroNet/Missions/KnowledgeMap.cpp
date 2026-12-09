// Loading, creating, destroying and querying the KnowledgeMap table, and revealing the objects
// a text key lists. Declared in KnowledgeMap.h.
//
// Retail: freelancer.exe.

#include "KnowledgeMap.h"

#include "Core/Player.h"
#include "Core/Globals.h"

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"        // INI_Reader
#include "Common/Reputation.h" // Reputation::get_id / get_name
#include "Common/CmnMisc.h"
#include "Common/FixedString.h"    // TString<16>
#include "Common/Universe.h"   // Universe::get_system / get_base / get_zone

#include <stdint.h>

KnowledgeMap* g_KnowledgeMap = nullptr;

// Helpers local to this file.
namespace
{
    // The find every method inlines (FUN_0052c7a0 / FUN_00432240 / FUN_0041bd10 lower_bound,
    // then `end or Key < node key` is a miss).
    KnowledgeMapEntry const* KnowledgeFind(KnowledgeMap const* map, unsigned key)
    {
        std::map<unsigned, KnowledgeMapEntry>::const_iterator const it = map->Entries.find(key);
        if (it == map->Entries.end())
        {
            return nullptr;
        }
        return &it->second;
    }

    // One {Id, Flags} line of MarkKnown's walk; both writes notify the server.
    void KnowledgeMarkLine(unsigned id, unsigned char flags)
    {
        unsigned char known = 0;
        if (GetPlayerVisitFlags(id, &known, 0, 0))
        {
            if ((unsigned char)(flags & known) == flags)
            {
                return;
            }
            SetPlayerVisitFlags(id, (unsigned char)(known | flags), true);
            return;
        }
        SetPlayerVisitFlags(id, flags, true);
    }
} // namespace

// Retail: 0x00459470
void KnowledgeMap::Load()
{
    char path[0x100];
    GetFileSysPath(path, "interface\\KnowledgeMap.ini", nullptr);
    INIReader reader;
    if (!reader.Open(path, false) || !reader.ReadHeader())
    {
        return;
    }
    do
    {
        if (!reader.IsHeader("KnowledgeMapTable") || !reader.ReadValue())
        {
            continue;
        }
        do
        {
            if (!reader.IsValue("map"))
            {
                continue;
            }
            unsigned const key = (unsigned)(int)reader.GetValueFloat(0);
            unsigned id = CreateID(reader.GetValueString(1));
            unsigned char const flags =
                (unsigned char)(int)reader.GetValueFloat(2);
            if ((flags & 0x40) != 0)
            {
                // A faction (empty name for a missing value).
                char const* const nickname = reader.GetValueString(1);
                FixedString<16> name;
                name.Length = 0;
                name.Data[0] = '\0';
                if (nickname != nullptr)
                {
                    name.Length = CopyBoundedString(name.Data, 0x10, nickname);
                }
                id = Reputation::GetID(name);
            }

            std::map<unsigned, KnowledgeMapEntry>::iterator const it = Entries.find(key);
            if (it == Entries.end())
            {
                KnowledgeMapEntry entry;
                entry.ID = id;
                entry.Flags = flags;
                Entries.insert(std::pair<unsigned const, KnowledgeMapEntry>(key, entry));
            }
            else
            {
                KnowledgeMapLink link;
                link.ID = id;
                link.Flags = flags;
                it->second.More.push_front(link);
            }
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

// Retail: 0x00459210
void KnowledgeMap::MarkKnown(unsigned key)
{
    KnowledgeMapEntry const* const entry = KnowledgeFind(this, key);
    if (entry == nullptr)
    {
        return;
    }
    KnowledgeMarkLine(entry->ID, entry->Flags);
    for (std::forward_list<KnowledgeMapLink>::const_iterator it = entry->More.begin();
         it != entry->More.end(); ++it)
    {
        KnowledgeMarkLine(it->ID, it->Flags);
    }
}

// Retail: 0x004592b0
bool KnowledgeMap::Resolve(FmtStr const* text, unsigned* outID, unsigned char* outFlags)
{
    KnowledgeMapEntry const* entry = KnowledgeFind(this, text->GetMadLibID());
    if (entry == nullptr)
    {
        for (FmtStr::Val const* val = text->GetHead(); val != nullptr; val = val->Next)
        {
            unsigned key = 0;
            switch (val->TypeTag)
            {
            case FmtStr::TAG_STRING:
                key = val->Value;
                // Marked known through DAT_0066d334 (not this) first.
                g_KnowledgeMap->MarkKnown(key);
                break;
            case FmtStr::TAG_SYSTEM:
                key = (unsigned)Universe::GetSystem(val->Value)->GetStridName();
                break;
            case FmtStr::TAG_BASE: // BASE vtable +0x8 (strid_name)
                key = (unsigned)Universe::GetBase(val->Value)->StridName;
                break;
            case FmtStr::TAG_REP_GROUP:
                key = Reputation::GetName(val->Value);
                break;
            default:
                continue;
            }
            entry = KnowledgeFind(this, key);
            if (entry != nullptr)
            {
                break;
            }
        }
        if (entry == nullptr)
        {
            return false;
        }
    }
    *outID = entry->ID;
    *outFlags = entry->Flags;
    return true;
}

// Retail: 0x00459830
void KnowledgeMapCreate()
{
    if (g_KnowledgeMap != nullptr)
    {
        return;
    }
    KnowledgeMap* const map = new KnowledgeMap();
    map->Load();
    g_KnowledgeMap = map;
}

// Retail: 0x00459900
void KnowledgeMapDestroy()
{
    KnowledgeMap* const map = g_KnowledgeMap;
    if (map == nullptr)
    {
        return;
    }
    delete map;
    g_KnowledgeMap = nullptr;
}

// Retail: 0x00459930
void KnowledgeMapReveal(unsigned key)
{
    if (g_KnowledgeMap != nullptr)
    {
        g_KnowledgeMap->MarkKnown(key);
    }
}

// Retail: 0x00459950
void KnowledgeMapRevealFmtStr(FmtStr const* text)
{
    if (g_KnowledgeMap == nullptr)
    {
        return;
    }
    g_KnowledgeMap->MarkKnown(text->GetMadLibID());

    // DAT_0066d334 is re-read for every call.
    for (FmtStr::Val const* val = text->GetHead(); val != nullptr; val = val->Next)
    {
        switch (val->TypeTag)
        {
        case FmtStr::TAG_STRING:
            g_KnowledgeMap->MarkKnown(val->Value);
            break;
        case FmtStr::TAG_SYSTEM:
        {
            unsigned const key =
                (unsigned)Universe::GetSystem(val->Value)->GetStridName();
            g_KnowledgeMap->MarkKnown(key);
            break;
        }
        case FmtStr::TAG_BASE:
        {
            unsigned const key =
                (unsigned)Universe::GetBase(val->Value)->StridName;
            g_KnowledgeMap->MarkKnown(key);
            break;
        }
        case FmtStr::TAG_REP_GROUP:
        {
            unsigned const key = Reputation::GetName(val->Value);
            g_KnowledgeMap->MarkKnown(key);
            break;
        }
        case FmtStr::TAG_ZONE_ID: // only a zone that exists
        {
            Universe::IZone const* const zone = Universe::GetZone(val->Value);
            if (zone != nullptr)
            {
                g_KnowledgeMap->MarkKnown((unsigned)zone->GetName());
            }
            break;
        }
        case FmtStr::TAG_FMT_STR: // a nested FmtStr
            KnowledgeMapRevealFmtStr(val->Subtree);
            break;
        default:
            break;
        }
    }
}

// Retail: 0x00459ad0
bool KnowledgeMapLookupFmtStr(FmtStr const* text, unsigned* outID, unsigned char* outFlags)
{
    if (g_KnowledgeMap == nullptr)
    {
        return false;
    }
    return g_KnowledgeMap->Resolve(text, outID, outFlags);
}
