// The level-of-detail ranges of the client archetypes: the FLODNode list an archetype's [LOD]
// sections build, its copy, the pick of the farthest range and the two level_of_detail globals.
//
// Retail: freelancer.exe, Client\cmn\ArchLod.cpp.

#pragma once

#include <cstddef>

class INIReader;

namespace Archetype
{
    // freelancer.exe FUN_004023f0 node: 0x34, next at +0x30, CRC at +0x24.
    struct FLODNode
    {
        float Ranges[9];        // up to eight ranges, then -1.0f in the slot after the last one
        unsigned ObjCRC;
        unsigned char Applied;  // 0 at creation (FUN_00402310 / FUN_004023f0); 1 on the head and
                                // the matched node once applied (.text:00401fbe); no reader found
        int MinSpecLOD;
        FLODNode* Next;
    };

    static_assert(sizeof(FLODNode) == 0x34, "LOD node sizeof 0x34");
    static_assert(offsetof(FLODNode, ObjCRC) == 0x24, "LOD CRC +0x24");
    static_assert(offsetof(FLODNode, MinSpecLOD) == 0x2C, "MinSpecLOD +0x2C");
    static_assert(offsetof(FLODNode, Next) == 0x30, "LOD next +0x30");

    // Frees every node of the list from head on.
    void FreeLODList(FLODNode* head);

    // FUN_00402310 -- an LODranges or MinSpecLOD value into *nodeSlot (made when null); false for
    // any other value.
    bool ReadLODValue(INIReader* reader, FLODNode** nodeSlot);

    // FUN_004023f0 -- one [LOD] section into a new node at the front of *head.
    void ApplyLODSection(FLODNode** head, INIReader* reader);

    // FUN_004022b0 (cdecl) -- store the two ArchLod globals: DAT_00616470 (byte) and
    // DAT_006101d4 (float, the LOD distance scale). Caller: the level_of_detail apply
    // LAB_005b4560.
    void SetArchLODGlobals(unsigned char mute, float scale);
    // FUN_004022d0 (cdecl) -- *OutScale = DAT_006101d4 when OutScale is not null; returns the
    // byte DAT_00616470. Caller: the gameobj draw submit FUN_00539980.
    unsigned char GetArchLODGlobals(float* outScale);

    // FUN_004022f0 (cdecl) -- the LOD ranges of the list applied to the engine archetype (blended
    // from blendSource first when it is not null); returns the farthest range, -1 for no archetype.
    float ComputeLODPick(long engineIndex, FLODNode* lodHead, float const* blendSource, bool solarOrShip);

    // FUN_00402500 -- frees *destSlot's list and leaves the slot empty (see the definition).
    void CopyLODChain(FLODNode** destSlot, FLODNode* source);
}
