// Loading, creating, destroying and querying the KnowledgeMap table, and revealing the objects
// a text key lists. Declared in knowledge_map.h.
//
// Retail: freelancer.exe.

#include "NeuroNet/Missions/knowledge_map.h"

#include "Core/player_state.h" // GetPlayerVisitFlagsRetail / SetPlayerVisitFlagsRetail (FUN_004c4da0 / FUN_004c4e00)
#include "Core/globals.h"                // CopyBoundedString (FUN_00417c50)

#include "Common/FLIDMaker.h"         // CreateID
#include "Common/INIReader.h"        // INI_Reader
#include "Common/Reputation.h" // Reputation::get_id / get_name
#include "Common/CmnMisc.h"       // GetFileSysPath
#include "Common/Text.h"       // FmtStr
#include "Common/FixedString.h"    // TString<16>
#include "Common/Universe.h"   // Universe::get_system / get_base / get_zone

#include <stdint.h>

KnowledgeMap* g_KnowledgeMap = nullptr; // DAT_0066d334

namespace
{
    // The find every method inlines (FUN_0052c7a0 / FUN_00432240 / FUN_0041bd10 lower_bound,
    // then `end or Key < node key` is a miss).
    KnowledgeMapEntry const* KnowledgeFind(KnowledgeMap const* map, unsigned key)
    {
        std::map<unsigned, KnowledgeMapEntry>::const_iterator const it = map->m_Entries.find(key);
        if (it == map->m_Entries.end())
        {
            return nullptr;
        }
        return &it->second;
    }

    // One {Id, Flags} line of MarkKnown's walk; both writes notify the server.
    void KnowledgeMarkLine(unsigned id, unsigned char flags)
    {
        unsigned char known = 0;
        if (GetPlayerVisitFlagsRetail(id, &known, 0, 0))
        {
            if ((unsigned char)(flags & known) == flags)
            {
                return;
            }
            SetPlayerVisitFlagsRetail(id, (unsigned char)(known | flags), true);
            return;
        }
        SetPlayerVisitFlagsRetail(id, flags, true);
    }
}

void KnowledgeMap::Load()
{
    // FUN_00459470.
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
                name.length = 0;
                name.data[0] = '\0';
                if (nickname != nullptr)
                {
                    name.length = CopyBoundedString(name.data, 0x10, nickname);
                }
                id = Reputation::GetID(name);
            }

            std::map<unsigned, KnowledgeMapEntry>::iterator const it = m_Entries.find(key);
            if (it == m_Entries.end())
            {
                KnowledgeMapEntry entry;
                entry.id = id;
                entry.flags = flags;
                m_Entries.insert(std::pair<unsigned const, KnowledgeMapEntry>(key, entry));
            }
            else
            {
                KnowledgeMapLink link;
                link.id = id;
                link.flags = flags;
                it->second.more.push_front(link);
            }
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

void KnowledgeMap::MarkKnown(unsigned key)
{
    // FUN_00459210 (RET 4).
    KnowledgeMapEntry const* const entry = KnowledgeFind(this, key);
    if (entry == nullptr)
    {
        return;
    }
    KnowledgeMarkLine(entry->id, entry->flags);
    for (std::forward_list<KnowledgeMapLink>::const_iterator it = entry->more.begin();
         it != entry->more.end(); ++it)
    {
        KnowledgeMarkLine(it->id, it->flags);
    }
}

bool KnowledgeMap::Resolve(FmtStr const* text, unsigned* outID, unsigned char* outFlags)
{
    // FUN_004592b0 (RET 0xc).
    KnowledgeMapEntry const* entry = KnowledgeFind(this, text->m_MadLibID);
    if (entry == nullptr)
    {
        for (FmtStr::Val const* val = text->m_Head; val != nullptr; val = val->m_Next)
        {
            unsigned key = 0;
            switch (val->m_TypeTag)
            {
            case FmtStr::TAG_STRING:
                key = val->value;
                // Marked known through DAT_0066d334 (not this) first.
                g_KnowledgeMap->MarkKnown(key);
                break;
            case FmtStr::TAG_SYSTEM:
                key = (unsigned)Universe::GetSystem(val->value)->GetStridName();
                break;
            case FmtStr::TAG_BASE: // BASE vtable +0x8 (strid_name)
                key = (unsigned)Universe::GetBase(val->value)->m_StridName;
                break;
            case FmtStr::TAG_REP_GROUP:
                key = Reputation::GetName(val->value);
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
    *outID = entry->id;
    *outFlags = entry->flags;
    return true;
}

void KnowledgeMapCreate()
{
    // FUN_00459830.
    if (g_KnowledgeMap != nullptr)
    {
        return;
    }
    KnowledgeMap* const map = new KnowledgeMap();
    map->Load();
    g_KnowledgeMap = map;
}

void KnowledgeMapDestroy()
{
    // FUN_00459900.
    KnowledgeMap* const map = g_KnowledgeMap;
    if (map == nullptr)
    {
        return;
    }
    delete map; // FUN_00459060 + FUN_005b7e1d
    g_KnowledgeMap = nullptr;
}

void KnowledgeMapReveal(unsigned key)
{
    // FUN_00459930.
    if (g_KnowledgeMap != nullptr)
    {
        g_KnowledgeMap->MarkKnown(key);
    }
}

void KnowledgeMapRevealFmtStr(FmtStr const* text)
{
    // FUN_00459950.
    if (g_KnowledgeMap == nullptr)
    {
        return;
    }
    g_KnowledgeMap->MarkKnown(text->m_MadLibID);

    // DAT_0066d334 is re-read for every call.
    for (FmtStr::Val const* val = text->m_Head; val != nullptr; val = val->m_Next)
    {
        switch (val->m_TypeTag)
        {
        case FmtStr::TAG_STRING:
            g_KnowledgeMap->MarkKnown(val->value);
            break;
        case FmtStr::TAG_SYSTEM:
        {
            unsigned const key =
                (unsigned)Universe::GetSystem(val->value)->GetStridName();
            g_KnowledgeMap->MarkKnown(key);
            break;
        }
        case FmtStr::TAG_BASE:
        {
            unsigned const key =
                (unsigned)Universe::GetBase(val->value)->m_StridName;
            g_KnowledgeMap->MarkKnown(key);
            break;
        }
        case FmtStr::TAG_REP_GROUP:
        {
            unsigned const key = Reputation::GetName(val->value);
            g_KnowledgeMap->MarkKnown(key);
            break;
        }
        case FmtStr::TAG_ZONE_ID: // only a zone that exists
        {
            Universe::IZone const* const zone = Universe::GetZone(val->value);
            if (zone != nullptr)
            {
                g_KnowledgeMap->MarkKnown((unsigned)zone->GetName());
            }
            break;
        }
        case FmtStr::TAG_FMT_STR: // a nested FmtStr
            KnowledgeMapRevealFmtStr(val->subtree);
            break;
        default:
            break;
        }
    }
}

bool KnowledgeMapLookupFmtStr(FmtStr const* text, unsigned* outID, unsigned char* outFlags)
{
    // FUN_00459ad0.
    if (g_KnowledgeMap == nullptr)
    {
        return false;
    }
    return g_KnowledgeMap->Resolve(text, outID, outFlags);
}
