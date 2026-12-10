// The level-of-detail ranges of the client archetypes: the FLODNode list an archetype's [LOD]
// sections build, its copy, the pick of the farthest range and the two level_of_detail globals.
//
// Retail: freelancer.exe, Client\cmn\ArchLod.cpp.

#pragma once

#include <cstddef>

class INIReader;

namespace Archetype
{
    // The ranges of one [LOD] section for one part (ObjCRC 0 for any part), linked into the
    // archetype's list.
    struct FLODNode
    {
        float Ranges[9];        // up to eight ranges, then -1.0f in the slot after the last one
        unsigned ObjCRC;
        // 0 at creation; 1 on the head and the matched node once applied; nothing reads it.
        unsigned char Applied;
        int MinSpecLOD;
        FLODNode* Next;
    };

    static_assert(sizeof(FLODNode) == 0x34, "LOD node sizeof 0x34");
    static_assert(offsetof(FLODNode, ObjCRC) == 0x24, "LOD CRC +0x24");
    static_assert(offsetof(FLODNode, MinSpecLOD) == 0x2C, "MinSpecLOD +0x2C");
    static_assert(offsetof(FLODNode, Next) == 0x30, "LOD next +0x30");

    // Frees every node of the list from head on.
    void FreeLODList(FLODNode* head);

    // An LODranges or MinSpecLOD value into *nodeSlot (made when null); false for
    // any other value.
    bool ReadLODValue(INIReader* reader, FLODNode** nodeSlot);

    // One [LOD] section into a new node at the front of *head.
    void ApplyLODSection(FLODNode** head, INIReader* reader);

    // Stores the two level_of_detail globals: the mute byte and the LOD distance scale. The
    // level_of_detail option calls it.
    void SetArchLODGlobals(unsigned char mute, float scale);
    // *outScale = the LOD distance scale when outScale is not null; returns the mute byte. The
    // game object draw submit calls it.
    unsigned char GetArchLODGlobals(float* outScale);

    // The LOD ranges of the list applied to the engine archetype (blended
    // from blendSource first when it is not null); returns the farthest range, -1 for no archetype.
    float ComputeLODPick(long engineIndex, FLODNode* lodHead, float const* blendSource, bool solarOrShip);

    // Frees *destSlot's list and leaves the slot empty (see the definition).
    void CopyLODChain(FLODNode** destSlot, FLODNode* source);
}
