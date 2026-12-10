// The base class of every space object Content tracks per system: solar NPCs and the ship
// base (NPC ships and the player ship).
//
// Solar NPCs are in SolarNpc.h; the ship base (ContentShipBase.h) is shared by the NPC ships
// and the player ship. The class name is the port's.
//
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "Common/Csys.h"
#include "Common/FixedString.h"

#include <vector>

struct CContentPlayerStateBase;   // ContentPlayerState.h: refcounted reputation handle
struct CContentBase;              // BaseDB.h
struct CSystemInfo;               // SystemInfo.h

// Construction parameters. Derived parameter blocks embed it: CContentShipParams and
// CSolarNpcDesc.
struct CContentSpaceObjParams
{
    CContentPlayerStateBase* ReputationHandle = nullptr;
    CContentBase* Base = nullptr;
    // The ctor zeroes Length and Name[0] only.
    FixedString<0x30> Nickname;
    CSystemInfo* System = nullptr;
    // -1 = default hit points. Written by the mission ship spawn from the slot's hit_points,
    // read by the NPC ship create as ShipInfo::HitPts.
    int HitPoints = -1;

    CContentSpaceObjParams();
    // Every parameter block's dtor ends with the release of ReputationHandle: it is a
    // releasing handle; the space object copies it raw (no AddRef).
    ~CContentSpaceObjParams();
    // Runs at the head of the CContentShipParams copy.
    CContentSpaceObjParams(CContentSpaceObjParams const& other);
    CContentSpaceObjParams& operator=(CContentSpaceObjParams const&) = delete;
};

// One of the eight slots of CContentSpaceObj::Attackers. CombatReputation.cpp fills it on the
// ATTACKING player's ship, keyed by the damaged object.
struct SpaceObjAttacker
{
    unsigned int VictimID;     // the damaged object's id; 0 = free slot
    // +relativeDamage * 50 per hit, +10 when more than a second passed since
    // HostilityTime.
    float Hostility;
    float FirstTime;           // time the attacker was first recorded
    float LastTime;            // time of the latest hit; the lowest is recycled
    float HostilityTime;       // time of the last +10 step
    unsigned char Warned;     // Hostility > 25 reported (DAMAGE_REPUTATION, Provoked 0)
    unsigned char Provoked;   // Hostility >= 50 reported (Provoked 1)
};

// An element of CContentSpaceObj::PendingComms: one line of a mission dialog. The whole
// vector is assigned by StartMissionDialog and the system info.
struct SpaceObjPendingComm
{
    // Unused members of the original are left out; the note below marks them.
    unsigned int Key;          // the dialog line after which this one is spoken
    unsigned int TextID;       // the line's id, SendComm's text id
    unsigned int TargetID;     // the addressee's SpaceObj id, SendComm's target id
    // The original has a dword here that the dialog loader zeroes; nothing reads it.
};

// GetPlacement's output: orientation first, then position.
struct SpaceObjPlacement
{
    Matrix Orientation;
    Vector Position;

    // Identity orientation, the position.
    void SetAt(Vector const* atPosition);
    // The point transformed by the placement (CI3DMathEngine
    // TransformXform).
    Vector TransformPoint(Vector const* point) const;
};

class CContentSpaceObj
{
public:
    explicit CContentSpaceObj(CContentSpaceObjParams const* params);
    virtual ~CContentSpaceObj();
    // The only virtual is the destructor. CContentShipBase adds IsNpcShip() and CSolarNpc
    // adds IsInCombat().

    // Only the second argument is read.
    void SendPendingComm(unsigned int unused1, unsigned int key, unsigned int unused3);
    // -1 without a handle.
    unsigned int GetAffiliation() const;
    // -1 without a handle.
    int GetReputation() const;
    void SetSystem(CSystemInfo* inSystem);
    CSystemInfo* GetSystem() const
    {
        return System;
    }
    void GetPlacement(SpaceObjPlacement* out) const;
    void GetPosition(Vector* out) const;
    void GetOrientation(Matrix* out) const;
    void GetMotion(Vector& outLinear, Vector& outAngular) const;
    void DestroySpaceObj();
    // Always returns true.
    bool FindOrAllocAttacker(unsigned int victimID, SpaceObjAttacker** out);

    unsigned int SpaceObjID;                              // 0 from the ctor
    CContentPlayerStateBase* ReputationHandle;            // not released by the dtor

    CContentBase* Base;

    CSystemInfo* System;

    SpaceObjAttacker Attackers[8];
    FixedString<0x30> Nickname;
    std::vector<SpaceObjPendingComm> PendingComms;
};
