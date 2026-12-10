// The jump gates and trade lanes of a system: SystemJump, the trade-lane rings and TradeLane.
// The code is in SystemInfoTradeLanes.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "X86Math/X86Math.h"

#include <utility>
#include <vector>

struct SystemZone;

// A jump gate / jump hole of the system ([Object] archetype jumpgate / jumphole), element
// of CSystemInfo's jump list.
struct SystemJump
{
    // The archetype of the jump object; also the random missions' jump preference values
    // (0 there = either).
    enum JumpType
    {
        JUMP_GATE = 1,          // jumpgate
        JUMP_HOLE = 2,          // jumphole
    };

    unsigned int ObjectID;      // pub::GetNicknameID(nickname)
    JumpType Type;
    Vector Position;            // "pos"
    unsigned int GotoSystem;    // "goto" value 0 (pub::GetSystemID)
    unsigned int GotoObject;    // "goto" value 1 (pub::GetNicknameID)
};

// A Trade_Lane_Ring [Object], value of the loader's local map keyed by the ring nickname;
// consumed by CSystemInfo::BuildTradeLanes.
struct TradeLaneRingInfo
{
    unsigned int ObjectID;
    Vector Position;                // "pos"
    // Copied whole. Rotation = "rotate" (identity when absent); the loader zeroes the
    // translation and never sets it.
    Transform Placement;
    unsigned int PrevRing;          // "prev_ring"
    unsigned int NextRing;          // "next_ring"
    unsigned int Reputation;        // "reputation" (uninitialised when absent)
};

// One ring of a trade lane. Built by CSystemInfo::BuildTradeLanes from the loader's ring map
// and by CSystemInfo::RebuildTradeLanes from the live ring objects.
struct TradeLaneRing
{
    unsigned int ObjectID;
    Vector Position;
    Transform Placement;           // translation always zero
    unsigned int Reputation;        // ring "reputation"; -1 from RebuildTradeLanes

    // The default constructor in the original: id 0, identity rotation, zero translation,
    // reputation -1.
    void InitEmpty();
};

// Element of TradeLane::RingCandidates: the zones around one ring whose population can
// attack the lane. Only CSystemInfo::RebuildTradeLanes writes it, from CollectRingCandidates.
struct TradeLaneRingCandidates
{
    int RingIndex = 0;                                         // index into Rings
    // {patrol zone, its tradelane_attack} for the zones near the ring with a patrol path
    // whose population is partly hostile to the ring's faction.
    std::vector<std::pair<SystemZone*, float>> Candidates;
    float MaxWeight = 0.0f;                                    // max of .second
};

// A trade lane of the system, element of CSystemInfo's lane list. Default values from
// BuildTradeLanes / RebuildTradeLanes.
struct TradeLane
{
    std::vector<TradeLaneRing> Rings;          // prev_ring -> next_ring order
    Vector StartPosition;                       // ring with no prev_ring (else unset)
    Vector EndPosition;                         // ring with no next_ring (else unset)
    Transform Placement;                       // rotation of the first ring taken
    // The ids of the ships travelling the lane forward (towards the last ring) / backward.
    // CSystemInfo::AddTradeLaneShip appends (GameSupport msg 0x16), RemoveTradeLaneShip
    // removes (GameSupport msg 0x17, SpaceSupport).
    std::vector<unsigned int> ForwardShips;
    std::vector<unsigned int> BackwardShips;
    // The game time a ship last left ForwardShips / BackwardShips (RemoveTradeLaneShip); -1
    // until then.
    float LastForwardLeaveTime = -1.0f;
    float LastBackwardLeaveTime = -1.0f;
    float MaxWeight = 0.0f;                     // RebuildTradeLanes: max over RingCandidates
    // The game time of the last trade-lane attack roll (SpawnTradeLaneAttack); 0 = never.
    float LastAttackTime = 0.0f;
    std::vector<TradeLaneRingCandidates> RingCandidates;

    TradeLane();
};
