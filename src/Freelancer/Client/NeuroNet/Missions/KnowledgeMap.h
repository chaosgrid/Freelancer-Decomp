// The KnowledgeMap: the table loaded from interface\KnowledgeMap.ini that makes the player know
// (set the visit flags of) the objects listed under a text's key when the text is read, such as
// a mission offer, a news item or a NeuroNet caption.
//
// Retail: freelancer.exe.

#pragma once

// Retail 0x00459060..0x00459d80, the singleton DAT_0066d334 -- the
// table interface\KnowledgeMap.ini ([KnowledgeMapTable], `map = key, nickname, flags`) loads:
// reading a text whose ids is a key (a mission offer, a news item, a NeuroNet caption) makes
// the player "know" every object listed under that key, i.e. sets its visit flags
// (FUN_004c4e00, IServer::SetVisitedState).
//
// Retail object: operator_new(0x14) -- a VC6 std::map (allocator byte, head node +0x04, own nil
// node +0x08, +0x0c byte, size +0x10) of key -> {Id, Flags byte, Next}. The first entry of a
// key lives in the tree node (+0x10 Id, +0x14 Flags, +0x18 Next); every further line with the
// same key is a 0xc-byte {Id, Flags, Next} node linked in right after it.

#include <forward_list>
#include <map>

struct FmtStr;

// One further `map` line of a key (retail 0xc-byte link node).
struct KnowledgeMapLink
{
    unsigned id;          // +0x00
    unsigned char flags;  // +0x04
};

// The tree node's value: the key's first line and the lines linked after it.
struct KnowledgeMapEntry
{
    unsigned id;                              // node +0x10
    unsigned char flags;                      // node +0x14
    std::forward_list<KnowledgeMapLink> more; // node +0x18 -- newest line first
};

struct KnowledgeMap
{
    // FUN_00459470 -- read interface\KnowledgeMap.ini into Entries.
    void Load();
    // FUN_00459210 (thiscall, RET 4) -- every object listed under Key gets its visit flags
    // raised to include the line's flags (server notified).
    void MarkKnown(unsigned key);
    // FUN_004592b0 (thiscall, RET 0xc) -- the first line of the key Text names: its mad-lib ids,
    // else (in list order) a raw-ids value (marked known first), a system's / base's strid_name
    // or a faction's name. True with *OutId / *OutFlags on a hit.
    bool Resolve(FmtStr const* text, unsigned* outID, unsigned char* outFlags);

    std::map<unsigned, KnowledgeMapEntry> m_Entries;
};

// DAT_0066d334.
extern KnowledgeMap* g_KnowledgeMap;

// FUN_00459830 (cdecl) -- make and load the singleton when there is none. Caller: FUN_0045a100.
void KnowledgeMapCreate();
// FUN_00459900 (cdecl) -- free the singleton (FUN_00459060 + delete). Caller: FUN_0045a140.
void KnowledgeMapDestroy();
// FUN_00459930 (cdecl) -- MarkKnown(Key) when the singleton exists. Callers: the rollover /
// ToolTip code (NNRolloverControl.cpp).
void KnowledgeMapReveal(unsigned key);
// FUN_00459950 (cdecl) -- with the singleton: MarkKnown on Text's mad-lib ids, then on every
// value: 's' the raw ids, 'S' the system's strid_name, 'B' the base's strid_name, 'F' the
// faction's name, 'Z' a found zone's name; a nested FmtStr ('!') recurses.
void KnowledgeMapRevealFmtStr(FmtStr const* text);
// FUN_00459ad0 (cdecl) -- Resolve on the singleton; false without one. Caller: ScriptSequence.cpp.
bool KnowledgeMapLookupFmtStr(FmtStr const* text, unsigned* outID, unsigned char* outFlags);
