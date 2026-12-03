// The base class of every space object Content tracks per system: solar NPCs and the ship
// base (NPC ships and the player ship).
//
// Solar NPCs are TU24 (SolarNpc.h); the TU50 ship base (ContentShipBase.h) is shared by the NPC
// ships (TU43) and the player ship (TU46). Retail vtable 06fb464c has one slot (scalar
// deleting dtor FUN_06eb7210), size 0x118. No RTTI in Content; the class name is the port's.
//
// Retail: Content.dll, TU20 (06eb6c00-06eb7360).

#pragma once

#include "Common/INIReader.h"       // Vector
#include "Common/Csys.h"      // Matrix
#include "Common/FixedString.h"   // TString

#include <vector>

struct CContentPlayerStateBase;   // ContentPlayerState.h: refcounted reputation handle (FUN_06eb6be0)
struct CContentBase;              // BaseDB.h (TU17 record, FUN_06eac0c0)
struct CSystemInfo;               // SystemInfo.h (TU58)

// Construction parameters. Derived parameter blocks embed it: TU50's at +0, TU24's at +0x48.
struct CContentSpaceObjParams
{
    CContentPlayerStateBase* m_ReputationHandle = nullptr;   // +0x00
    CContentBase* m_Base = nullptr;                          // +0x04
    // +0x08: the ctor zeroes Length and Name[0] only.
    FixedString<0x30> m_Nickname;                                // +0x08
    CSystemInfo* m_System = nullptr;                         // +0x3c
    // +0x40: -1 = default hit points. Written by the mission ship spawn from the slot's
    // hit_points, read by the TU43 ship create as ShipInfo::HitPts.
    int m_HitPoints = -1;

    // FUN_06eb7260.
    CContentSpaceObjParams();
    // Every parameter block's dtor ends with FUN_06f28e10 on its +0: the +0 member is a
    // releasing handle; the space object copies it raw (no AddRef).
    ~CContentSpaceObjParams();
    // Inlined at the head of the TU50 block copy ctor FUN_06f73680.
    CContentSpaceObjParams(CContentSpaceObjParams const& other);
    CContentSpaceObjParams& operator=(CContentSpaceObjParams const&) = delete;
};

static_assert(sizeof(CContentSpaceObjParams) == 0x44, "CContentSpaceObjParams size");

// One of the eight attacker slots at +0x14 (0x18 bytes). TU56 (CombatReputation.cpp) fills it
// on the ATTACKING player's ship, keyed by the damaged object.
struct SpaceObjAttacker
{
    unsigned int victimID;     // +0x00 the damaged object's id; 0 = free slot
    // +0x04: +relativeDamage * 50 per hit, +10 when more than a second passed since
    // hostilityTime.
    float hostility;
    float firstTime;           // +0x08 time the attacker was first recorded
    float lastTime;            // +0x0c time of the latest hit; the lowest is recycled
    float hostilityTime;       // +0x10 time of the last +10 step
    unsigned char warned;     // +0x14 Hostility > 25 reported (message 0x1005, word 0 = 0)
    unsigned char provoked;   // +0x15 Hostility >= 50 reported (word 0 = 1)
};

static_assert(sizeof(SpaceObjAttacker) == 0x18, "FSpaceObjAttacker size");

// +0x108 vector element (0x10 bytes): one line of a mission dialog (TU28, the +0x6c part of
// a dialog line). The whole vector is assigned by StartMissionDialog and TU58.
struct SpaceObjPendingComm
{
    unsigned int key;          // +0x00 the dialog line after which this one is spoken
    unsigned int textID;       // +0x04 the line's id, SendComm's TextId
    unsigned int targetID;     // +0x08 the addressee's SpaceObj id, SendComm's TargetId
    unsigned int Field_0x0c;   // +0x0c 0 from the TU28 dialog loader; SendPendingComm (FUN_06eb6e00) only moves it when
                               // erasing
};

static_assert(sizeof(SpaceObjPendingComm) == 0x10, "FSpaceObjPendingComm size");

// Message 0x1001 sent to controller 0 by the combat_state_notification overrides of the solar
// NPC (TU24) and the NPC ship (TU43): the three callback arguments, then the system id.
struct SpaceObjCombatStateMsg
{
    unsigned int type;         // +0x00 CSNType
    unsigned int param1;       // +0x04
    unsigned int param2;       // +0x08
    unsigned int systemID;     // +0x0c
};

static_assert(sizeof(SpaceObjCombatStateMsg) == 0x10, "FSpaceObjCombatStateMsg size");

// FUN_06eb70a0 output (0x30 bytes): orientation first, then position.
struct SpaceObjPlacement
{
    Matrix m_Orientation;        // +0x00
    Vector m_Position;           // +0x24

    // FUN_06f5be70 (RET 4): identity orientation, the position.
    void SetAt(Vector const* atPosition);
    // FUN_06f5c6d0 (RET 8): the point transformed by the placement (CI3DMathEngine slot
    // +0x28, TransformXform).
    Vector TransformPoint(Vector const* point) const;
};

static_assert(sizeof(SpaceObjPlacement) == 0x30, "FSpaceObjPlacement size");

class CContentSpaceObj
{
public:
    // FUN_06eb7190.
    explicit CContentSpaceObj(CContentSpaceObjParams const* params);
    // FUN_06eb7230; slot 0 FUN_06eb7210.
    virtual ~CContentSpaceObj();
    // Retail's vtable has only the destructor. CContentShipBase defines virtual IsNpcShip() at
    // +0x04; CSolarNpc defines virtual IsInCombat() at +0x04.

    // FUN_06eb6e00 (only the second argument is read).
    void SendPendingComm(unsigned int unused1, unsigned int key, unsigned int unused3);
    // FUN_06eb7070: -1 without a handle.
    unsigned int GetAffiliation() const;
    // FUN_06eb7080: -1 without a handle.
    int GetReputation() const;
    // FUN_06eb7090.
    void SetSystem(CSystemInfo* inSystem);
    // FUN_06eea860 (in TU25's range, ICF-shared getter).
    CSystemInfo* GetSystem() const
    {
        return m_System;
    }
    // FUN_06eb70a0.
    void GetPlacement(SpaceObjPlacement* out) const;
    // FUN_06eb70f0.
    void GetPosition(Vector* out) const;
    // FUN_06eb7130.
    void GetOrientation(Matrix* out) const;
    // FUN_06eb7170.
    void GetMotion(Vector& outLinear, Vector& outAngular) const;
    // FUN_06f34670 (in TU43's range).
    void DestroySpaceObj();
    // FUN_06eb7280: always returns true.
    bool FindOrAllocAttacker(unsigned int victimID, SpaceObjAttacker** out);

    unsigned int m_SpaceObjID;                              // +0x04 0 from the ctor
    CContentPlayerStateBase* m_ReputationHandle;            // +0x08 not released by the dtor
    CContentBase* m_Base;                                   // +0x0c
    CSystemInfo* m_System;                                  // +0x10
    SpaceObjAttacker m_Attackers[8];                       // +0x14
    FixedString<0x30> m_Nickname;                               // +0xd4 (chars at +0xd8)
    std::vector<SpaceObjPendingComm> m_PendingComms;       // +0x108
};
