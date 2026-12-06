// The NN path objective state of a mission (MissionNNPath, held by the TU21 script mission) and
// its legs (NNPathLeg). The bodies are in MissionNNPath.cpp.
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

#pragma once

#include "Server/Controller.h"          // pub::Controller::Message

#include "MissionObjective.h"  // MissionOwnedObjectiveList
#include "Common/FixedString.h"
#include "Math/Math3D.h"                // Vector
#include "Server/Pub.h"

#include <cstdio>
#include <list>

class INIReader;
class CMissionObject;

// NNPathLeg::Kind.
enum NNPathLegKind
{
    NN_PATH_LEG_TRADE_LANE = 0,   // ObjectA / ObjectB are the rings of a trade lane
    NN_PATH_LEG_FLIGHT = 1       // plain flight from PointA to PointB
};

// One leg of the NN path (+0x5c list value, 0x24 bytes; node 0x2c, list ctor FUN_06eb79a0).
// Written by the TU53 path builder FUN_06f5ea40; read by mission slot 11 (FUN_06f1b9f0): a
// kind 0 leg gives two type 5 objectives (at PointA with ObjectA's reputation, then at PointB
// with ObjectB's), a kind 1 leg one objective at PointB with the path target's reputation.
struct NNPathLeg
{
    int kind;                                             // +0x00
    Vector pointA;                                        // +0x04
    Vector pointB;                                        // +0x10
    unsigned int objectA;                                 // +0x1c
    unsigned int objectB;                                 // +0x20
};

// MissionNNPath::State.
enum NNPathState
{
    NN_PATH_IDLE = 0,             // not started / reset
    NN_PATH_STARTED = 1,          // Act_NNPath / the trigger load
    NN_PATH_HEARTBEAT_SEEN = 2,    // the first heartbeat
    NN_PATH_TIMER_RUNNING = 3,     // the path timer runs
    NN_PATH_SUSPENDED = 4,        // timer suspended: entered on BaseExit / TRADELANE_ENTER, left on
                                 // TRADELANE_EXIT or SPACE_ENTER
    NN_PATH_ARRIVED = 5           // one leg left in the target's system
};

// The NN path objective state (0x88 bytes), held by the TU21 script mission at +0x21c. Built
// inline by the mission ctor, filled by Act_NNPath (LAB_06ecc610) or the trigger load
// (FUN_06f1c430), driven by the mission's messages (FUN_06f1be20 from FUN_06eb8f50). Its code
// is TU38; Rebuild builds the legs with TU53 BuildNNPath (FUN_06f5ea40, SpacePaths.h).
struct MissionNNPath
{
    // FUN_06f1be20: returns State.
    int HandleMessage(pub::Controller::Message messageID, void const* messageParms);
    // FUN_06f1c3f0: "nnpath = ..." line of the trigger save.
    void Save(FILE* file);
    // FUN_06f1c430: the "nnpath" key of the trigger load; starts the path.
    void Load(INIReader* reader, CMissionObject* inMission);
    // FUN_06f1c530: resolve the destination, rebuild the legs (FUN_06f5ea40) and the type 5
    // objectives (mission slot 11).
    void Rebuild();
    // FUN_06f1c7c0: send the path objectives (all but the first with bSkipFirst) to the
    // mission's player; bLaunched picks the first objective's type when the path is running.
    void SendObjectives(bool skipFirst, bool launched);
    // FUN_06f1c990.
    void Reset();

    bool IsActive() const { return m_Active != 0; }

private:
    // CActNNPath::Execute starts the path: it fills the destination, the ids, the mission and
    // the state.
    friend class CActNNPath;

    // A new timer id, stored, and its timer set on the mission's controller.
    void StartTimer();

    MissionOwnedObjectiveList m_Objectives;                // +0x00 (+0x10 Owner stays 0; the reset does not touch it)
    Vector m_Position = {0.0f, 0.0f, 0.0f};                 // +0x14 Act_NNPath f2..f4 or the target's position
    unsigned int m_TargetObjectID = 0;                      // +0x20 resolved from Label
    float m_TargetRadius = 0.0f;                            // +0x24 pub::SpaceObj::GetRadius of the target
    FixedString<0x30> m_Label = {0, {0}};                       // +0x28 Act_NNPath s2 (object label)
    std::list<NNPathLeg> m_Legs;                           // +0x5c
    int m_TravelIDs = 1;                                    // +0x68 Act_NNPath i0: ids of the path objectives
    int m_TargetIDs = 1;                                    // +0x6c Act_NNPath i1: ids once the target is one leg away
    unsigned int m_SystemID = 0;                            // +0x70 Act_NNPath s3/s5 (else the player's system)
    unsigned char m_Active = 0;                            // +0x74 Act_NNPath / Load 1, reset 0
    // +0x78: 1 started (Act_NNPath / Load), 2 first heartbeat seen, 3 timer running, 4 suspended
    // (msg 2 BaseExit / 0x16 TRADELANE_ENTER), 5 arrived (Rebuild: one leg left in the target's
    // system).
    int m_State = 0;
    unsigned int m_TimerID = 0;                             // +0x7c pub::SetTimer id (DAT_06fce76c)
    CMissionObject* m_Mission = nullptr;                    // +0x80 Act_NNPath writes the mission
    unsigned char m_Arrived = 0;                           // +0x84 set once with State 5
};
