// The KnowledgeMap: the table loaded from interface\KnowledgeMap.ini that makes the player know
// (set the visit flags of) the objects listed under a text's key when the text is read, such as
// a mission offer, a news item or a NeuroNet caption.
//
// Retail: freelancer.exe.

#pragma once

// The file holds [KnowledgeMapTable] sections of `map = key, nickname, flags` lines. Knowing an
// object sets its visit flags (IServer::SetVisitedState). The first line of a key lives in its
// entry; every further line with the same key is a link in the entry's More list.

#include <forward_list>
#include <map>

struct FmtStr;

// One further `map` line of a key.
struct KnowledgeMapLink
{
    unsigned ID;
    unsigned char Flags;
};

// The key's first line and the lines linked after it.
struct KnowledgeMapEntry
{
    unsigned ID;
    unsigned char Flags;
    std::forward_list<KnowledgeMapLink> More; // newest line first
};

struct KnowledgeMap
{
    // Read interface\KnowledgeMap.ini into Entries.
    void Load();
    // Every object listed under key gets its visit flags
    // raised to include the line's flags (server notified).
    void MarkKnown(unsigned key);
    // The first line of the key text names: its mad-lib ids,
    // else (in list order) a raw-ids value (marked known first), a system's / base's strid_name
    // or a faction's name. True with *outID / *outFlags on a hit.
    bool Resolve(FmtStr const* text, unsigned* outID, unsigned char* outFlags);

    std::map<unsigned, KnowledgeMapEntry> Entries;
};

extern KnowledgeMap* g_KnowledgeMap;

// Make and load the singleton when there is none.
void KnowledgeMapCreate();
// Free the singleton.
void KnowledgeMapDestroy();
// MarkKnown(key) when the singleton exists. Callers: the rollover /
// ToolTip code (NNRolloverControl.cpp).
void KnowledgeMapReveal(unsigned key);
// With the singleton: MarkKnown on text's mad-lib ids, then on every value: TAG_STRING the raw
// ids, TAG_SYSTEM the system's strid_name, TAG_BASE the base's strid_name, TAG_REP_GROUP the
// faction's name, TAG_ZONE_ID a found zone's name; a nested FmtStr (TAG_FMT_STR) recurses.
void KnowledgeMapRevealFmtStr(FmtStr const* text);
// Resolve on the singleton; false without one. Caller: ScriptSequence.cpp.
bool KnowledgeMapLookupFmtStr(FmtStr const* text, unsigned* outID, unsigned char* outFlags);
