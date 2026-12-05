// The jump gates and trade lanes of a system: SystemJump, the trade-lane rings and TradeLane.
// The code is in SystemInfoTradeLanes.cpp.
//
// Retail: Content.dll, TU58.

#pragma once

#include "Common/INIReader.h"     // Vector
#include "X86Math/X86Math.h"        // Matrix

#include <utility>
#include <vector>

struct SystemZone;

// A jump gate / jump hole of the system ([Object] archetype jumpgate / jumphole), +0x10c
// vector element, retail 0x1c bytes (plain copy).
struct SystemJump
{
    unsigned int objectID;      // +0x00 pub::GetNicknameId(nickname)
    int type;                   // +0x04 1 = jumpgate, 2 = jumphole
    Vector position;            // +0x08 "pos"
    unsigned int gotoSystem;    // +0x14 "goto" value 0 (pub::GetSystemID)
    unsigned int gotoObject;    // +0x18 "goto" value 1 (pub::GetNicknameId)
};

// A Trade_Lane_Ring [Object], value of the loader's local map keyed by the ring nickname
// (retail 0x4c bytes); consumed by FUN_06f76b10.
struct TradeLaneRingInfo
{
    unsigned int objectID;          // +0x00
    Vector position;                // +0x04 "pos"
    // +0x10: 0x30-byte transform copied whole (FUN_06f594c0). Rotation = "rotate" (identity
    // when absent); the loader zeroes the translation and never sets it.
    Transform placement;
    unsigned int prevRing;          // +0x40 "prev_ring"
    unsigned int nextRing;          // +0x44 "next_ring"
    unsigned int reputation;        // +0x48 "reputation" (uninitialised when absent)
};

// One ring of a trade lane, retail 0x44 bytes (member-wise copy FUN_06f31000). Built by
// FUN_06f76b10 from the loader's ring map and by FUN_06f77090 from the live ring objects.
struct TradeLaneRing
{
    unsigned int m_ObjectID;          // +0x00
    Vector m_Position;                // +0x04
    Transform m_Placement;           // +0x10 translation always zero
    unsigned int m_Reputation;        // +0x40 ring "reputation"; -1 from FUN_06f77090

    // FUN_06f67050 (the default constructor in the original, also inlined in FUN_06f62120,
    // FUN_06f62290 and FUN_06f62440): id 0, identity rotation, zero translation,
    // reputation -1.
    void InitEmpty();
};

// +0x88 element of TradeLane, retail 0x18 bytes (dtor FUN_06f98760): the zones around one
// ring whose population can attack the lane. Only FUN_06f77090 writes it, from FUN_06f778e0.
struct TradeLaneRingCandidates
{
    int ringIndex = 0;                                         // +0x00 index into Rings
    // +0x04: {patrol zone, its tradelane_attack} for the zones near the ring with a patrol
    // path whose population is partly hostile to the ring's faction.
    std::vector<std::pair<SystemZone*, float>> candidates;
    float maxWeight = 0.0f;                                    // +0x14 max of .second
};

// A trade lane of the system, m_SystemInfo +0xe8 element, retail 0x98 bytes: copy ctor
// FUN_06f2ff40, dtor FUN_06f305d0 (member-wise). Default values from FUN_06f76b10 /
// FUN_06f77090.
struct TradeLane
{
    std::vector<TradeLaneRing> rings;          // +0x00 prev_ring -> next_ring order
    Vector startPosition;                       // +0x10 ring with no prev_ring (else unset)
    Vector endPosition;                         // +0x1c ring with no next_ring (else unset)
    Transform placement;                       // +0x28 rotation of the first ring taken
    // +0x58 / +0x68 (copy FUN_06eb6560): the ids of the ships travelling the lane forward
    // (towards the last ring) / backward. FUN_06f78110 appends (GameSupport msg 0x16),
    // FUN_06f78dd0 removes (GameSupport msg 0x17, SpaceSupport).
    std::vector<unsigned int> forwardShips;
    std::vector<unsigned int> backwardShips;
    // +0x78 / +0x7c: the game time a ship last left forwardShips / backwardShips
    // (FUN_06f78dd0); -1 until then.
    float lastForwardLeaveTime = -1.0f;
    float lastBackwardLeaveTime = -1.0f;
    float maxWeight = 0.0f;                     // +0x80 FUN_06f77090: max over ringCandidates
    // +0x84: the game time of the last trade-lane attack roll (FUN_06f782e0); 0 = never.
    float lastAttackTime = 0.0f;
    std::vector<TradeLaneRingCandidates> ringCandidates;  // +0x88 FUN_06f77090

    TradeLane();
};
