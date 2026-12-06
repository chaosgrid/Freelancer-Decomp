// Implementation of the [m_ObjList] directives declared in MissionObjList.h: the loader, the
// factory, and Parse / Execute / Save of every directive class.
//
// Retail: Content.dll, TU40 (06f24670-06f28f60).

#include "MissionObjList.h"

#include "NPCs/ContentShipBase.h"
#include "Core/ContentPlayerState.h"   // FindContentPlayerStateByShip, CContentPlayerShip
#include "SpaceSupport/DockQueues.h"           // RemoveFromFormation (FUN_06f67090), SetDockEquipment
#include "Encounters/Formations.h"           // Formation, FindFormation
#include "NPCs/ContentNpcShip.h"              // CContentNpcShip
#include "SpaceSupport/NpcShipEventList.h"
#include "Core/ContentRef.h"            // RefHandle (LoadObjList's local directive handle)
#include "Universe/SystemInfo.h"
#include "Core/StaticIDs.h"     // TU40's 16 static-init thunks 06f24670-06f24850
#include "Core/ContentInternal.h"      // SubtractVectors (FUN_06eeaee0)
#include "Common/DirectiveOps.h"   // FACE_KIND_OBJECT / FACE_KIND_POINT
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Port/BitCast.h"

#include <cstring>

// Helpers local to this file.
namespace
{
    // The ships in m_SystemInfo::m_SpaceObjs are NPC ships (added by TU43 and TU53, both after
    // FUN_06f336a0); TU40 reads their ship fields at raw offsets.
    CContentNpcShip* AsNpcShip(CContentSpaceObj* object)
    {
        return static_cast<CContentNpcShip*>(object);
    }

    // Inlined in every Execute (FUN_06eea860, FUN_06f73ac0 with ship +0x170).
    unsigned int FindTargetID(CContentShipBase* ship, FixedString<0x30> const* name)
    {
        CSystemInfo* system = ship->GetSystem();
        if (system == nullptr)
            return 0;
        return system->FindObjectIDByName(name, ship->GetControllerID());
    }

    // The inlined priority default (FUN_06f57c80).
    void DefaultPriority(pub::AI::CBaseOp* op, CContentShipBase* ship)
    {
        if (op->m_Priority == 0)
            op->m_Priority = (uint32_t)ship->GetPriority();
    }

    // The inlined mute before a goto / guide / follow (IsSpacePopShip = FUN_06f33e80,
    // IsCommMuted = FUN_06f33ff0, StartTimer = FUN_06f68630 on DAT_06fd1bd8; 10.0f is
    // DAT_06fb8e24).
    void MuteNpcShip(CContentShipBase* ship)
    {
        if (!ship->IsNpcShip())
            return;
        CContentNpcShip* npcShip = static_cast<CContentNpcShip*>(ship);
        if (npcShip->IsSpacePopShip())
            return;
        if (npcShip->IsCommMuted())
            return;
        g_NpcShipEvents.StartTimer(npcShip, 10.0f);
    }

    // The inlined SubmitState to the ship's formation mates (Avoidance and the zone
    // directives): every other object of the ship's system with the same +0x154 (none when
    // the ship's is -1).
    void SubmitStateToFormation(CContentShipBase* ship, pub::AI::CBaseOp* op)
    {
        CSystemInfo* system = ship->GetSystem();
        if (system == nullptr)
            return;
        for (std::list<CContentSpaceObj*>::const_iterator it = system->GetSpaceObjs().begin();
             it != system->GetSpaceObjs().end(); ++it)
        {
            CContentNpcShip* other = AsNpcShip(*it);
            if (other->GetSpaceObjID() == ship->GetSpaceObjID())
                continue;
            if (ship->GetFormationID() == NO_FORMATION_ID)
                continue;
            if (other->GetFormationID() != ship->GetFormationID())
                continue;
            pub::AI::SubmitState(other->GetSpaceObjID(), op);
        }
    }

    // Value 0 of the goto keys: "goto" leaves both flags, "goto_no_cruise" sets m_GotoNoCruise,
    // "goto_cruise" m_GotoCruise.
    void ParseGotoKind(char const* kind, uint8_t* noCruise, uint8_t* cruise)
    {
        if (_stricmp(kind, "goto") == 0)
            return;
        if (_stricmp(kind, "goto_no_cruise") == 0)
        {
            *noCruise = 1;
            return;
        }
        if (_stricmp(kind, "goto_cruise") == 0)
            *cruise = 1;
    }
} // namespace

// ---------------------------------------------------------------------------------------
// Factory and loader
// ---------------------------------------------------------------------------------------

// FUN_06f24870. The base part is FUN_06f25050 in cases 3-6, 0xa-0x10 and 0x15, inline
// elsewhere; the sizes are on the classes in the header.
bool __cdecl CreateObjListDirective(int type, CObjListDirective** out)
{
    CObjListDirective* directive = nullptr;
    switch (type)
    {
    case OBJLIST_AVOIDANCE: directive = new CObjListAvoidance(); break;
    case OBJLIST_DELAY: directive = new CObjListDelay(); break;
    case OBJLIST_IDLE: directive = new CObjListIdle(); break;
    case OBJLIST_GOTO_SHIP: directive = new CObjListGotoShip(); break;
    case OBJLIST_GOTO_SPLINE: directive = new CObjListGotoSpline(); break;
    case OBJLIST_GOTO_VEC: directive = new CObjListGotoVec(); break;
    case OBJLIST_TRAIL: directive = new CObjListTrail(); break;
    case OBJLIST_FOLLOW: directive = new CObjListFollow(); break;
    case OBJLIST_GUIDE: directive = new CObjListGuide(); break;
    case OBJLIST_GUIDE_SHIP: directive = new CObjListGuideShip(); break;
    case OBJLIST_FACE: directive = new CObjListFace(); break;
    case OBJLIST_SET_LIFE_TIME: directive = new CObjListSetLifeTime(); break;
    case OBJLIST_SET_PRIORITY: directive = new CObjListSetPriority(); break;
    case OBJLIST_STAY_IN_RANGE: directive = new CObjListStayInRange(); break;
    case OBJLIST_STAY_OUT_OF_RANGE: directive = new CObjListStayOutOfRange(); break;
    case OBJLIST_MAKE_NEW_FORMATION: directive = new CObjListMakeNewFormation(); break;
    case OBJLIST_FOLLOW_PLAYER: directive = new CObjListFollowPlayer(); break;
    case OBJLIST_BREAK_FORMATION: directive = new CObjListBreakFormation(); break;
    case OBJLIST_CANCEL_OBJECTIVE: directive = new CObjListCancelObjective(); break;
    case OBJLIST_DOCK: directive = new CObjListDock(); break;
    case OBJLIST_INSTANT_TRADELANE: directive = new CObjListInstantTradelane(); break;
    case OBJLIST_LAUNCH: directive = new CObjListLaunch(); break;
    case OBJLIST_WAIT_FOR_PLAYER_MANEUVER: directive = new CObjListWaitForPlayerManeuver(); break;
    case OBJLIST_TRACTOR_BEAM: directive = new CObjListTractorBeam(); break;
    default: break;
    }
    *out = directive;
    return directive != nullptr;
}

// Types and helpers local to this file.
namespace
{
    struct ObjListKey
    {
        char const* key;
        int type;
    };

    // The is_value chain of FUN_06f25260, in retail order.
    ObjListKey const g_ObjListKeys[] =
    {
        {"Avoidance", OBJLIST_AVOIDANCE},
        {"BreakFormation", OBJLIST_BREAK_FORMATION},
        {"CancelObjective", OBJLIST_CANCEL_OBJECTIVE},
        {"Delay", OBJLIST_DELAY},
        {"Idle", OBJLIST_IDLE},
        {"Dock", OBJLIST_DOCK},
        {"InstantTradelane", OBJLIST_INSTANT_TRADELANE},
        {"Follow", OBJLIST_FOLLOW},
        {"Guide", OBJLIST_GUIDE},
        {"GuideShip", OBJLIST_GUIDE_SHIP},
        {"GotoShip", OBJLIST_GOTO_SHIP},
        {"GotoSpline", OBJLIST_GOTO_SPLINE},
        {"GotoVec", OBJLIST_GOTO_VEC},
        {"Face", OBJLIST_FACE},
        {"Launch", OBJLIST_LAUNCH},
        {"MakeNewFormation", OBJLIST_MAKE_NEW_FORMATION},
        {"FollowPlayer", OBJLIST_FOLLOW_PLAYER},
        {"SetPriority", OBJLIST_SET_PRIORITY},
        {"SetLifeTime", OBJLIST_SET_LIFE_TIME},
        {"StayInRange", OBJLIST_STAY_IN_RANGE},
        {"StayOutOfRange", OBJLIST_STAY_OUT_OF_RANGE},
        {"Trail", OBJLIST_TRAIL},
        {"WaitForPlayerManeuver", OBJLIST_WAIT_FOR_PLAYER_MANEUVER},
    };
} // namespace

// FUN_06f25260. "system" and unknown keys are skipped. Name is clamped to 0xff. The list
// holds the one reference left once the creation reference is released.
void __cdecl LoadObjList(INIReader* reader, std::list<CObjListDirective*>* list,
                         unsigned int* outNickname)
{
    *outNickname = CreateID("");
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            *outNickname = CreateID(reader->GetValueString());
            continue;
        }
        if (reader->IsValue("system"))
            continue;

        int type = -1;
        for (int index = 0; index < (int)(sizeof(g_ObjListKeys) / sizeof(g_ObjListKeys[0]));
             ++index)
        {
            if (reader->IsValue(g_ObjListKeys[index].key))
            {
                type = g_ObjListKeys[index].type;
                break;
            }
        }
        if (type < 0)
            continue;

        // The creation reference lives in a local handle (FUN_06f28e10); the list takes its
        // own reference.
        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(type, &directive.pointer);
        directive->SetName(reader->GetLinePtr());
        directive->Parse(reader);
        list->push_back(directive);
        directive->AddRef();
    }
}

// ---------------------------------------------------------------------------------------
// 0 Avoidance
// ---------------------------------------------------------------------------------------

// FUN_06f25f60 (AdvanceDirective = FUN_06f57b00).
bool CObjListAvoidance::Execute(CContentShipBase* ship)
{
    pub::AI::SubmitState(ship->GetSpaceObjID(), &m_Op);
    SubmitStateToFormation(ship, &m_Op);
    ship->AdvanceDirective();
    return true;
}

// FUN_06f25fe0.
void CObjListAvoidance::Parse(INIReader* reader)
{
    m_Op.m_FlagID = 0;
    m_Op.m_Value = _stricmp(reader->GetValueString(0), "true") == 0 ? 1 : 0;
}

// 06ea1450.
int CObjListAvoidance::GetType()
{
    return OBJLIST_AVOIDANCE;
}

// FUN_06f26020.
void CObjListAvoidance::SetAvoidance(bool avoid)
{
    m_Op.m_FlagID = 0;
    m_Op.m_Value = avoid ? 1 : 0;
}

// ---------------------------------------------------------------------------------------
// 1 Delay, 2 Idle
// ---------------------------------------------------------------------------------------

// FUN_06f27900 (SubmitDirective = FUN_06f57c60).
bool CObjListDelay::Execute(CContentShipBase* ship)
{
    DefaultPriority(&m_Op, ship);
    return ship->SubmitDirective(&m_Op);
}

// FUN_06f27950.
void CObjListDelay::Parse(INIReader* reader)
{
    m_Op.m_DelaySeconds = reader->GetValueFloat(0);
}

// 06ee9e10.
int CObjListDelay::GetType()
{
    return OBJLIST_DELAY;
}

// FUN_06f27940.
void CObjListDelay::SetDelay(float seconds)
{
    m_Op.m_DelaySeconds = seconds;
}

// FUN_06f27900 (the Delay body, ICF-folded).
bool CObjListIdle::Execute(CContentShipBase* ship)
{
    DefaultPriority(&m_Op, ship);
    return ship->SubmitDirective(&m_Op);
}

// 06ee9660.
int CObjListIdle::GetType()
{
    return OBJLIST_IDLE;
}

// ---------------------------------------------------------------------------------------
// 3 GotoShip, 4 GotoSpline, 5 GotoVec
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // FUN_06f263a0, the Execute of GotoSpline and GotoVec. An object name that does not
    // resolve finishes the directive.
    bool ExecuteGotoToObject(CContentShipBase* ship, pub::AI::CDirectiveGotoOp* op,
                             FixedString<0x30> const* objectName)
    {
        if (objectName->length != 0)
        {
            unsigned int id = FindTargetID(ship, objectName);
            op->m_TetherObjectID = id;
            if ((id & ID_VALUE_MASK) == 0)
            {
                ship->AdvanceDirective();
                return true;
            }
        }
        DefaultPriority(op, ship);
        MuteNpcShip(ship);
        return ship->SubmitDirective(op);
    }
} // namespace

// Inlined in factory case 3.
CObjListGotoShip::CObjListGotoShip()
{
    m_TargetName.Clear();
    m_ObjectName.Clear();
}

// FUN_06f26040. A name that does not resolve finishes the directive.
bool CObjListGotoShip::Execute(CContentShipBase* ship)
{
    if (m_TargetName.length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_TargetName);
        m_Op.m_TargetID = (int32_t)id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    if (m_ObjectName.length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_ObjectName);
        m_Op.m_TetherObjectID = id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    DefaultPriority(&m_Op, ship);
    MuteNpcShip(ship);
    return ship->SubmitDirective(&m_Op);
}

// FUN_06f26190.
void CObjListGotoShip::Parse(INIReader* reader)
{
    m_FailTextID = 1;
    ParseGotoKind(reader->GetValueString(0), &m_Op.m_GotoNoCruise, &m_Op.m_GotoCruise);
    m_Op.m_GotoKind = GOTO_KIND_OBJECT;
    m_TargetName = reader->GetValueString(1);
    m_Op.m_ArrivalRange = reader->GetValueFloat(2);
    m_Op.m_FlyThrough = _stricmp(reader->GetValueString(3), "true") == 0 ? 1 : 0;
    if (!reader->IsValueEmpty(4))
        m_Op.m_MaxSpeed = (float)reader->GetValueInt(4);
    if (reader->IsValueEmpty(5))
        return;
    m_ObjectName = reader->GetValueString(5);
    m_Op.m_TetherNearRange = (float)reader->GetValueInt(6);
    m_Op.m_TetherFarRange = (float)reader->GetValueInt(7);
    if (!reader->IsValueEmpty(8))
        m_Op.m_TetherCruiseRatio = BitCast<uint32_t>((float)reader->GetValueFloat(8));
    if (!reader->IsValueEmpty(9))
        m_FailTextID = reader->GetValueInt(9);
}

// 06f5e540.
int CObjListGotoShip::GetType()
{
    return OBJLIST_GOTO_SHIP;
}

// FUN_06f26150.
void CObjListGotoShip::SetTarget(unsigned int const* targetID, float range, float param3)
{
    m_Op.m_GotoKind = GOTO_KIND_OBJECT;
    m_Op.m_TargetID = (int32_t)(*targetID);
    m_Op.m_FlyThrough = 0;
    m_Op.m_ArrivalRange = range;
    m_Op.m_MaxSpeed = param3;
}

// Inlined in factory case 4.
CObjListGotoSpline::CObjListGotoSpline()
{
    m_ObjectName.Clear();
}

bool CObjListGotoSpline::Execute(CContentShipBase* ship)
{
    return ExecuteGotoToObject(ship, &m_Op, &m_ObjectName);
}

// FUN_06f26e60. m_GotoKind = 2 (a spline); the four points come in the
// value order 2, 0, 1, 3 (values 1-3 -> +0x144, 4-6 -> +0x12c, 7-9 -> +0x138, 10-12 ->
// +0x150); m_ArrivalRange is a float here.
void CObjListGotoSpline::Parse(INIReader* reader)
{
    m_FailTextID = 1;
    ParseGotoKind(reader->GetValueString(0), &m_Op.m_GotoNoCruise, &m_Op.m_GotoCruise);
    m_Op.m_GotoKind = GOTO_KIND_SPLINE;

    // DirectiveGotoOp declares the spline points and m_TetherCruiseRatio as integers; the
    // float's bits are stored.
    m_Op.m_SplineP0X = BitCast<uint32_t>((float)reader->GetValueFloat(1));
    m_Op.m_SplineP0Y = BitCast<uint32_t>((float)reader->GetValueFloat(2));
    m_Op.m_SplineP0Z = BitCast<uint32_t>((float)reader->GetValueFloat(3));
    m_Op.m_SplineP1X = BitCast<uint32_t>((float)reader->GetValueFloat(4));
    m_Op.m_SplineP1Y = BitCast<uint32_t>((float)reader->GetValueFloat(5));
    m_Op.m_SplineP1Z = BitCast<uint32_t>((float)reader->GetValueFloat(6));
    m_Op.m_SplineP2X = BitCast<uint32_t>((float)reader->GetValueFloat(7));
    m_Op.m_SplineP2Y = BitCast<uint32_t>((float)reader->GetValueFloat(8));
    m_Op.m_SplineP2Z = BitCast<uint32_t>((float)reader->GetValueFloat(9));
    m_Op.m_SplineP3X = BitCast<uint32_t>((float)reader->GetValueFloat(10));
    m_Op.m_SplineP3Y = BitCast<uint32_t>((float)reader->GetValueFloat(11));
    m_Op.m_SplineP3Z = BitCast<uint32_t>((float)reader->GetValueFloat(12));

    m_Op.m_ArrivalRange = reader->GetValueFloat(13);
    m_Op.m_FlyThrough = reader->GetValueBool(14) ? 1 : 0;
    if (!reader->IsValueEmpty(15))
        m_Op.m_MaxSpeed = (float)reader->GetValueInt(15);
    if (reader->IsValueEmpty(16))
        return;
    m_ObjectName = reader->GetValueString(16);
    m_Op.m_TetherNearRange = (float)reader->GetValueInt(17);
    m_Op.m_TetherFarRange = (float)reader->GetValueInt(18);
    if (!reader->IsValueEmpty(19))
        m_Op.m_TetherCruiseRatio = BitCast<uint32_t>((float)reader->GetValueFloat(19));
    if (!reader->IsValueEmpty(20))
        m_FailTextID = reader->GetValueInt(20);
}

// 06f25080.
int CObjListGotoSpline::GetType()
{
    return OBJLIST_GOTO_SPLINE;
}

// Inlined in factory case 5.
CObjListGotoVec::CObjListGotoVec()
{
    m_ObjectName.Clear();
}

bool CObjListGotoVec::Execute(CContentShipBase* ship)
{
    return ExecuteGotoToObject(ship, &m_Op, &m_ObjectName);
}

// FUN_06f264d0. m_GotoKind = 1 (a point); the point and m_ArrivalRange are read as ints.
void CObjListGotoVec::Parse(INIReader* reader)
{
    m_FailTextID = 1;
    ParseGotoKind(reader->GetValueString(0), &m_Op.m_GotoNoCruise, &m_Op.m_GotoCruise);
    m_Op.m_GotoKind = GOTO_KIND_POINT;
    m_Op.m_Destination = {(float)reader->GetValueInt(1),
                      (float)reader->GetValueInt(2),
                      (float)reader->GetValueInt(3)};
    m_Op.m_ArrivalRange = (float)reader->GetValueInt(4);
    m_Op.m_FlyThrough = reader->GetValueBool(5) ? 1 : 0;
    if (!reader->IsValueEmpty(6))
        m_Op.m_MaxSpeed = (float)reader->GetValueInt(6);
    if (reader->IsValueEmpty(7))
        return;
    m_ObjectName = reader->GetValueString(7);
    m_Op.m_TetherNearRange = (float)reader->GetValueInt(8);
    m_Op.m_TetherFarRange = (float)reader->GetValueInt(9);
    if (!reader->IsValueEmpty(10))
        m_Op.m_TetherCruiseRatio = BitCast<uint32_t>((float)reader->GetValueFloat(10));
    if (!reader->IsValueEmpty(11))
        m_FailTextID = reader->GetValueInt(11);
}

// 06ee99a0.
int CObjListGotoVec::GetType()
{
    return OBJLIST_GOTO_VEC;
}

// FUN_06f26460.
void CObjListGotoVec::SetDestination(Vector const* destination, float range, float maxSpeed,
                                     unsigned int objectID, bool noCruise, bool cruise)
{
    m_Op.m_GotoKind = GOTO_KIND_POINT;
    m_Op.m_Destination = *destination;
    m_Op.m_ArrivalRange = range;
    m_Op.m_MaxSpeed = maxSpeed;
    m_Op.m_FlyThrough = 0;
    m_Op.m_GotoCruise = cruise ? 1 : 0;
    if ((objectID & ID_VALUE_MASK) != 0)
        m_Op.m_TetherObjectID = objectID;
    m_Op.m_GotoNoCruise = noCruise ? 1 : 0;
}

// ---------------------------------------------------------------------------------------
// 6 Trail, 7 Follow
// ---------------------------------------------------------------------------------------

// Inlined in factory case 6.
CObjListTrail::CObjListTrail()
{
    m_TargetName.Clear();
}

// LAB_06f27520. Retail calls vtbl +4 (IsNpcShip) and drops the result. A name that does not
// resolve finishes the directive.
bool CObjListTrail::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    if (m_TargetName.length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_TargetName);
        m_Op.m_TargetID = id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    DefaultPriority(&m_Op, ship);
    return ship->SubmitDirective(&m_Op);
}

// FUN_06f275d0.
void CObjListTrail::Parse(INIReader* reader)
{
    m_TargetName = reader->GetValueString(0);
    m_Op.m_TrailDistance = (float)reader->GetValueInt(1);
}

// 06f250c0.
int CObjListTrail::GetType()
{
    return OBJLIST_TRAIL;
}

// FUN_06f275b0.
void CObjListTrail::SetTarget(unsigned int const* targetID, float distance)
{
    m_Op.m_TargetID = *targetID;
    m_Op.m_TrailDistance = distance;
}

// Inlined in factory case 7.
CObjListFollow::CObjListFollow()
{
    m_TargetName.Clear();
}

// LAB_06f27340. A name that does not resolve finishes the directive.
bool CObjListFollow::Execute(CContentShipBase* ship)
{
    if (m_TargetName.length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_TargetName);
        m_Op.m_TargetID = id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    DefaultPriority(&m_Op, ship);
    MuteNpcShip(ship);
    return ship->SubmitDirective(&m_Op);
}

// FUN_06f27400. m_FollowDistance is read as an int; exactly -1.0 becomes 2500.0 (DAT_06fb8e2c).
void CObjListFollow::Parse(INIReader* reader)
{
    m_FailTextID = 1;
    m_TargetName = reader->GetValueString(0);
    m_Op.m_FollowDistance = (float)reader->GetValueInt(1);
    if (m_Op.m_FollowDistance == -1.0f)
        m_Op.m_FollowDistance = 2500.0f;
    if (!reader->IsValueEmpty(2))
    {
        m_Op.m_FollowOffsetX = (float)reader->GetValueInt(2);
        m_Op.m_FollowOffsetY = (float)reader->GetValueInt(3);
        m_Op.m_FollowOffsetZ = (float)reader->GetValueInt(4);
    }
    if (!reader->IsValueEmpty(5))
        m_Op.m_EngageRange = (float)reader->GetValueInt(5);
}

// 06f250d0.
int CObjListFollow::GetType()
{
    return OBJLIST_FOLLOW;
}

// ---------------------------------------------------------------------------------------
// 8 Guide, 9 GuideShip
// ---------------------------------------------------------------------------------------

// Inlined in factory case 8.
CObjListGuide::CObjListGuide()
{
    m_TargetName.Clear();
}

// LAB_06f266a0. Retail calls vtbl +4 and drops the result. A name that does not resolve
// finishes the directive.
bool CObjListGuide::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    if (m_TargetName.length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_TargetName);
        m_Op.m_GotoParams.m_TetherObjectID = id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    m_Op.m_FollowParams.m_TargetID = m_Op.m_GotoParams.m_TetherObjectID;
    DefaultPriority(&m_Op, ship);
    MuteNpcShip(ship);
    return ship->SubmitDirective(&m_Op);
}

// FUN_06f26810.
void CObjListGuide::Parse(INIReader* reader)
{
    m_FailTextID = 1;
    m_TargetName = reader->GetValueString(0);
    m_Op.m_FollowParams.m_FollowOffsetX = (float)reader->GetValueInt(1);
    m_Op.m_FollowParams.m_FollowOffsetY = (float)reader->GetValueInt(2);
    m_Op.m_FollowParams.m_FollowOffsetZ = (float)reader->GetValueInt(3);
    m_Op.m_GotoParams.m_GotoKind = GOTO_KIND_POINT;
    ParseGotoKind(reader->GetValueString(4), &m_Op.m_GotoParams.m_GotoNoCruise, &m_Op.m_GotoParams.m_GotoCruise);
    m_Op.m_GotoParams.m_Destination = {(float)reader->GetValueInt(5),
                                 (float)reader->GetValueInt(6),
                                 (float)reader->GetValueInt(7)};
    m_Op.m_GotoParams.m_ArrivalRange = (float)reader->GetValueInt(8);
    m_Op.m_GotoParams.m_FlyThrough = reader->GetValueBool(9) ? 1 : 0;
    m_Op.m_GotoParams.m_MaxSpeed = (float)reader->GetValueInt(10);
    m_Op.m_GotoParams.m_TetherNearRange = (float)reader->GetValueInt(11);
    m_Op.m_GotoParams.m_TetherFarRange = (float)reader->GetValueInt(12);
    if (!reader->IsValueEmpty(13))
        m_Op.m_StartFollowing = reader->GetValueBool(13) ? 1 : 0;
    if (!reader->IsValueEmpty(14))
        m_Op.m_FieldAC = reader->GetValueInt(14);
    if (!reader->IsValueEmpty(15))
        m_Op.m_SampleInterval = reader->GetValueFloat(15);
    if (!reader->IsValueEmpty(16))
        m_Op.m_ProgressHighThreshold = reader->GetValueFloat(16);
    if (!reader->IsValueEmpty(17))
        m_Op.m_ProgressLowThreshold = reader->GetValueFloat(17);
    if (!reader->IsValueEmpty(18))
        m_Op.m_CourseAngleThreshold = reader->GetValueFloat(18);
    if (!reader->IsValueEmpty(19))
        m_FailTextID = reader->GetValueInt(19);
}

// 06ee99a0.
int CObjListGuide::GetType()
{
    return OBJLIST_GOTO_VEC;
}

// FUN_06f26770.
void CObjListGuide::SetGuide(unsigned int const* targetID, Vector const* followOffset,
                             Vector const* destination, float range, bool noCruise,
                             bool cruise, bool startFollowing, bool flyThrough)
{
    m_Op.m_GotoParams.m_GotoKind = GOTO_KIND_POINT;
    m_Op.m_GotoParams.m_Destination = *destination;
    m_Op.m_GotoParams.m_FlyThrough = flyThrough ? 1 : 0;
    m_Op.m_GotoParams.m_ArrivalRange = range;
    m_Op.m_GotoParams.m_TetherObjectID = *targetID;
    m_Op.m_GotoParams.m_GotoNoCruise = noCruise ? 1 : 0;
    m_Op.m_GotoParams.m_GotoCruise = cruise ? 1 : 0;
    m_Op.m_GotoParams.m_TetherNearRange = 200.0f;
    m_Op.m_GotoParams.m_TetherFarRange = 500.0f;
    m_Op.m_FollowParams.m_TargetID = *targetID;
    m_Op.m_FollowParams.m_FollowOffsetX = followOffset->x;
    m_Op.m_FollowParams.m_FollowOffsetY = followOffset->y;
    m_Op.m_FollowParams.m_FollowOffsetZ = followOffset->z;
    m_Op.m_StartFollowing = startFollowing ? 1 : 0;
}

// Inlined in factory case 9.
CObjListGuideShip::CObjListGuideShip()
{
    m_ObjectName.Clear();
    m_TargetName.Clear();
}

// LAB_06f26a90. Retail calls vtbl +4 and drops the result. No Length test here: an empty name
// resolves to 0 and finishes the directive. The GetLocation result is never read.
bool CObjListGuideShip::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    unsigned int targetID = FindTargetID(ship, &m_TargetName);
    m_Op.m_GotoParams.m_TetherObjectID = targetID;
    if ((targetID & ID_VALUE_MASK) == 0)
    {
        ship->AdvanceDirective();
        return true;
    }
    unsigned int objectID = FindTargetID(ship, &m_ObjectName);
    m_Op.m_GotoParams.m_TargetID = (int32_t)objectID;
    if ((objectID & ID_VALUE_MASK) == 0)
    {
        ship->AdvanceDirective();
        return true;
    }
    m_Op.m_FollowParams.m_TargetID = m_Op.m_GotoParams.m_TetherObjectID;
    DefaultPriority(&m_Op, ship);
    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation((unsigned int)m_Op.m_GotoParams.m_TargetID, position,
                               orientation);
    MuteNpcShip(ship);
    return ship->SubmitDirective(&m_Op);
}

// FUN_06f26bb0. m_GotoKind = 0 (the goto target is an object).
void CObjListGuideShip::Parse(INIReader* reader)
{
    m_FailTextID = 1;
    m_TargetName = reader->GetValueString(0);
    m_Op.m_FollowParams.m_FollowOffsetX = (float)reader->GetValueInt(1);
    m_Op.m_FollowParams.m_FollowOffsetY = (float)reader->GetValueInt(2);
    m_Op.m_FollowParams.m_FollowOffsetZ = (float)reader->GetValueInt(3);
    m_Op.m_GotoParams.m_GotoKind = GOTO_KIND_OBJECT;
    ParseGotoKind(reader->GetValueString(4), &m_Op.m_GotoParams.m_GotoNoCruise, &m_Op.m_GotoParams.m_GotoCruise);
    m_ObjectName = reader->GetValueString(5);
    m_Op.m_GotoParams.m_ArrivalRange = (float)reader->GetValueInt(6);
    m_Op.m_GotoParams.m_FlyThrough = reader->GetValueBool(7) ? 1 : 0;
    m_Op.m_GotoParams.m_MaxSpeed = (float)reader->GetValueInt(8);
    m_Op.m_GotoParams.m_TetherNearRange = (float)reader->GetValueInt(9);
    m_Op.m_GotoParams.m_TetherFarRange = (float)reader->GetValueInt(10);
    if (!reader->IsValueEmpty(11))
        m_Op.m_StartFollowing = reader->GetValueBool(11) ? 1 : 0;
    if (!reader->IsValueEmpty(12))
        m_Op.m_FieldAC = reader->GetValueInt(12);
    if (!reader->IsValueEmpty(13))
        m_Op.m_SampleInterval = reader->GetValueFloat(13);
    if (!reader->IsValueEmpty(14))
        m_Op.m_ProgressHighThreshold = reader->GetValueFloat(14);
    if (!reader->IsValueEmpty(15))
        m_Op.m_ProgressLowThreshold = reader->GetValueFloat(15);
    if (!reader->IsValueEmpty(16))
        m_Op.m_CourseAngleThreshold = reader->GetValueFloat(16);
    if (!reader->IsValueEmpty(17))
        m_FailTextID = reader->GetValueInt(17);
}

// 06ee99a0.
int CObjListGuideShip::GetType()
{
    return OBJLIST_GOTO_VEC;
}

// ---------------------------------------------------------------------------------------
// 0xa Face
// ---------------------------------------------------------------------------------------

// Inlined in factory case 0xa.
CObjListFace::CObjListFace()
{
    m_TargetName.Clear();
}

// LAB_06f27150. Retail calls vtbl +4 and drops the result. A name that does not resolve
// finishes the directive.
bool CObjListFace::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    if (m_Op.m_Mode == FACE_KIND_OBJECT && m_TargetName.length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_TargetName);
        m_Op.m_TargetID = id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    DefaultPriority(&m_Op, ship);
    return ship->SubmitDirective(&m_Op);
}

// LAB_06f271f0. Any other mode name leaves Mode.
void CObjListFace::Parse(INIReader* reader)
{
    if (_stricmp(reader->GetValueString(0), "OBJECT") == 0)
        m_Op.m_Mode = FACE_KIND_OBJECT;
    else if (_stricmp(reader->GetValueString(0), "POINT") == 0)
        m_Op.m_Mode = FACE_KIND_POINT;

    if (m_Op.m_Mode == FACE_KIND_OBJECT)
    {
        m_TargetName = reader->GetValueString(1);
        if (!reader->IsValueEmpty(2))
            m_Op.m_KillEngine = reader->GetValueBool(2) ? 1 : 0;
        return;
    }
    if (m_Op.m_Mode != FACE_KIND_POINT)
        return;
    m_Op.m_FacePoint.x = reader->GetValueFloat(1);
    m_Op.m_FacePoint.y = reader->GetValueFloat(2);
    m_Op.m_FacePoint.z = reader->GetValueFloat(3);
    if (!reader->IsValueEmpty(4))
        m_Op.m_KillEngine = reader->GetValueBool(4) ? 1 : 0;
}

// 06f25070.
int CObjListFace::GetType()
{
    return OBJLIST_FACE;
}

// ---------------------------------------------------------------------------------------
// 0xb SetLifeTime, 0xc SetPriority
// ---------------------------------------------------------------------------------------

// LAB_06f282e0: NPC +0x1bc / +0x1c8, also on the formation mates. Retail calls vtbl +4 twice
// and drops the first result.
bool CObjListSetLifeTime::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    if (ship->IsNpcShip())
    {
        CContentNpcShip* npcShip = static_cast<CContentNpcShip*>(ship);
        npcShip->SetLongevity((float)m_LifeTime);
        npcShip->SetLifeTime((float)m_LifeTime);
    }
    CSystemInfo* system = ship->GetSystem();
    if (system != nullptr)
    {
        for (std::list<CContentSpaceObj*>::const_iterator it = system->GetSpaceObjs().begin();
             it != system->GetSpaceObjs().end(); ++it)
        {
            CContentNpcShip* other = AsNpcShip(*it);
            if (ship->GetSpaceObjID() == other->GetSpaceObjID())
                continue;
            if (ship->GetFormationID() == NO_FORMATION_ID)
                continue;
            if (other->GetFormationID() != ship->GetFormationID())
                continue;
            other->SetLongevity((float)m_LifeTime);
            other->SetLifeTime((float)m_LifeTime);
        }
    }
    ship->AdvanceDirective();
    return true;
}

// FUN_06f28390.
void CObjListSetLifeTime::Parse(INIReader* reader)
{
    m_LifeTime = reader->GetValueInt(0);
}

// 06f250e0.
int CObjListSetLifeTime::GetType()
{
    return OBJLIST_SET_LIFE_TIME;
}

// FUN_06f28260 (SetPriority = FUN_06f57c90).
bool CObjListSetPriority::Execute(CContentShipBase* ship)
{
    ship->SetPriority(&m_Priority);
    ship->AdvanceDirective();
    return true;
}

// FUN_06f28280.
void CObjListSetPriority::Parse(INIReader* reader)
{
    if (_stricmp(reader->GetValueString(0), "NORMAL") == 0)
    {
        m_Priority = 1;
        return;
    }
    if (_stricmp(reader->GetValueString(0), "ALWAYS_EXECUTE") == 0)
        m_Priority = 0;
}

// 06f250b0.
int CObjListSetPriority::GetType()
{
    return OBJLIST_SET_PRIORITY;
}

// ---------------------------------------------------------------------------------------
// 0xd StayInRange, 0xe StayOutOfRange
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // LAB_06f27cb0 / LAB_06f27fa0 (identical bodies). Mode 1 computes m_BoxMax - m_BoxMin
    // (FUN_06eeaee0) into a local nothing reads. A name that does not resolve finishes the
    // directive.
    bool ExecuteZone(CContentShipBase* ship, pub::AI::CSetZoneBehaviorParams* op,
                     FixedString<0x30> const* objectName)
    {
        if (op->m_Mode == pub::AI::CSetZoneBehaviorParams::ZONE_BOX)
        {
            Vector const unused = SubtractVectors(op->m_BoxMax, op->m_BoxMin);
            (void)unused;
        }
        if (objectName->length != 0)
        {
            unsigned int id = FindTargetID(ship, objectName);
            op->m_TargetID = id;
            if ((id & ID_VALUE_MASK) == 0)
            {
                ship->AdvanceDirective();
                return true;
            }
        }
        DefaultPriority(op, ship);
        pub::AI::SubmitState(ship->GetSpaceObjID(), op);
        SubmitStateToFormation(ship, op);
        ship->AdvanceDirective();
        return true;
    }

    // LAB_06f27df0 / LAB_06f280a0 after their first store (m_InvertMode = 0 / 1): a box (Mode
    // 1, op +0x24..+0x38), then a sphere (Mode 0) or a named object (Mode 2). The value after
    // them, when present and false, sets m_InvertMode = 2.
    void ParseZone(INIReader* reader, pub::AI::CSetZoneBehaviorParams* op,
                   FixedString<0x30>* objectName)
    {
        unsigned int index = 0;
        if (!reader->IsValueEmpty(5))
        {
            op->m_Mode = pub::AI::CSetZoneBehaviorParams::ZONE_BOX;
            op->m_BoxMin.x = reader->GetValueFloat(0);
            op->m_BoxMin.y = reader->GetValueFloat(1);
            op->m_BoxMin.z = reader->GetValueFloat(2);
            op->m_BoxMax.x = reader->GetValueFloat(3);
            op->m_BoxMax.y = reader->GetValueFloat(4);
            op->m_BoxMax.z = reader->GetValueFloat(5);
            index = 6;
        }
        // Retail quirk (06f27e7e): the box is followed by the is_value_empty(3) test, not
        // an else branch, so slot 3 decides the mode even after a box.
        if (!reader->IsValueEmpty(3))
        {
            op->m_Mode = pub::AI::CSetZoneBehaviorParams::ZONE_SPHERE;
            op->m_TargetPoint = {(float)reader->GetValueInt(index), (float)reader->GetValueInt(index + 1),
                               (float)reader->GetValueInt(index + 2)};
            op->m_Radius = (float)reader->GetValueInt(index + 3);
            index += 4;
        }
        else
        {
            op->m_Mode = pub::AI::CSetZoneBehaviorParams::ZONE_OBJECT;
            *objectName = reader->GetValueString(index);
            op->m_Radius = (float)reader->GetValueInt(index + 1);
            index += 2;
        }
        if (!reader->IsValueEmpty(index) && !reader->GetValueBool(index))
            op->m_InvertMode = pub::AI::CSetZoneBehaviorParams::INVERT_CLEAR_USER_ZONE;
    }
} // namespace

// Inlined in factory case 0xd.
CObjListStayInRange::CObjListStayInRange()
{
    m_ObjectName.Clear();
}

bool CObjListStayInRange::Execute(CContentShipBase* ship)
{
    return ExecuteZone(ship, &m_Op, &m_ObjectName);
}

void CObjListStayInRange::Parse(INIReader* reader)
{
    m_Op.m_InvertMode = pub::AI::CSetZoneBehaviorParams::INVERT_NORMAL;
    ParseZone(reader, &m_Op, &m_ObjectName);
}

// 06f250f0.
int CObjListStayInRange::GetType()
{
    return OBJLIST_STAY_IN_RANGE;
}

// FUN_06f27db0.
void CObjListStayInRange::SetSphere(Vector const* center, float radius)
{
    m_Op.m_TargetPoint = *center;
    m_Op.m_Radius = radius;
    m_Op.m_Mode = pub::AI::CSetZoneBehaviorParams::ZONE_SPHERE;
    m_Op.m_InvertMode = pub::AI::CSetZoneBehaviorParams::INVERT_NORMAL;
}

// Inlined in factory case 0xe.
CObjListStayOutOfRange::CObjListStayOutOfRange()
{
    m_ObjectName.Clear();
}

bool CObjListStayOutOfRange::Execute(CContentShipBase* ship)
{
    return ExecuteZone(ship, &m_Op, &m_ObjectName);
}

void CObjListStayOutOfRange::Parse(INIReader* reader)
{
    m_Op.m_InvertMode = pub::AI::CSetZoneBehaviorParams::INVERT_INVERTED;
    ParseZone(reader, &m_Op, &m_ObjectName);
}

// 06f25100.
int CObjListStayOutOfRange::GetType()
{
    return OBJLIST_STAY_OUT_OF_RANGE;
}

// ---------------------------------------------------------------------------------------
// 0xf MakeNewFormation, 0x10 FollowPlayer, 0x11 BreakFormation, 0x12 CancelObjective
// ---------------------------------------------------------------------------------------

// LAB_06f283b0 (FindSpaceObjByNickname = FUN_06f739c0, FormFormation = FUN_06f66ec0). Retail
// calls vtbl +4 and drops the result.
bool CObjListMakeNewFormation::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    std::list<CContentShipBase*> members;
    CSystemInfo* system = ship->GetSystem();
    if (system != nullptr)
    {
        members.push_back(ship);
        for (std::vector<FixedString<0x30>>::iterator it = m_MemberNames.begin();
             it != m_MemberNames.end(); ++it)
        {
            CContentSpaceObj* object = system->FindSpaceObjByNickname(it->data);
            if (object == nullptr || ship == nullptr)
                continue;
            if (object->GetSpaceObjID() == ship->GetSpaceObjID())
                continue;
            CContentNpcShip* member = AsNpcShip(object);
            member->CancelDirectives();
            members.push_back(member);
        }
        FormFormation(&members, m_Formation, m_AddFollowers);
    }
    ship->AdvanceDirective();
    return true;
}

// LAB_06f28560 (FindFormation = FUN_06efd1a0). The two slot counts (FUN_06efcaf0 /
// FUN_06efcac0) are dropped. "Player" is appended to the names like any other.
void CObjListMakeNewFormation::Parse(INIReader* reader)
{
    m_AddFollowers = false;
    unsigned int formationID = CreateID(reader->GetValueString(0));
    m_Formation = FindFormation(&formationID);
    if (m_Formation == nullptr)
        return;
    (void)m_Formation->CountShipSlots();
    (void)m_Formation->CountPlayerSlots();
    for (unsigned int index = 1; !reader->IsValueEmpty(index); ++index)
    {
        if (_stricmp(reader->GetValueString(index), "Player") != 0 &&
            _stricmp(reader->GetValueString(index), "ADD_FOLLOWERS") == 0)
        {
            m_AddFollowers = true;
            continue;
        }
        FixedString<0x30> name;
        name = reader->GetValueString(index);
        m_MemberNames.push_back(name);
    }
}

// 06f25110.
int CObjListMakeNewFormation::GetType()
{
    return OBJLIST_MAKE_NEW_FORMATION;
}

// FUN_06f28840. Retail calls vtbl +4 and drops the result, and builds a local list holding
// only the ship that nothing reads; the port keeps that local. The leader slot is the last
// slot when FUN_06efccd0 says it is the player's (no range check: an empty formation reads
// slot -1), else -1. Neither Formation nor the ship's system is null-checked. Each member
// follows the ship at 1000.0 with the offset slot(n) - slot(leader) (FUN_06efcb20). Returns
// the last SubmitDirective result (true without members).
bool CObjListFollowPlayer::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    bool result = true;
    std::list<CContentShipBase*> unusedShips;
    CSystemInfo* system = ship->GetSystem();
    unusedShips.push_back(ship);

    int slotCount = (int)m_Formation->m_Slots.size();
    int leaderSlot = -1;
    if (m_Formation->IsPlayerSlot(slotCount - 1))
        leaderSlot = slotCount - 1;

    unsigned int memberSlot = 0;
    for (std::vector<FixedString<0x30>>::iterator it = m_MemberNames.begin(); it != m_MemberNames.end();
         ++it)
    {
        CContentSpaceObj* object = system->FindSpaceObjByNickname(it->data);
        if (object == nullptr || ship == nullptr)
            continue;
        if (object->GetSpaceObjID() == ship->GetSpaceObjID())
            continue;
        CContentNpcShip* member = AsNpcShip(object);
        if (member->GetFormationSlot() != 0 && member->GetFormationID() != NO_FORMATION_ID)
            RemoveFromFormation(member);

        pub::AI::CDirectiveFollowOp followOp;
        followOp.m_TargetID = ship->GetSpaceObjID();
        followOp.m_FollowDistance = 1000.0f;
        Vector leaderPosition = m_Formation->GetSlotPosition((unsigned int)leaderSlot);
        Vector memberPosition = m_Formation->GetSlotPosition(memberSlot);
        ++memberSlot;
        followOp.m_FollowOffsetX = memberPosition.x - leaderPosition.x;
        followOp.m_FollowOffsetY = memberPosition.y - leaderPosition.y;
        followOp.m_FollowOffsetZ = memberPosition.z - leaderPosition.z;

        member->CancelDirectives();
        DefaultPriority(&followOp, member);
        result = member->SubmitDirective(&followOp);
    }
    ship->AdvanceDirective();
    return result;
}

// LAB_06f28ae0: values 1 .. slot count + 1 that are present are appended to the names.
void CObjListFollowPlayer::Parse(INIReader* reader)
{
    unsigned int formationID = CreateID(reader->GetValueString(0));
    m_Formation = FindFormation(&formationID);
    if (m_Formation == nullptr || m_Formation->m_Slots.empty())
        return;
    int last = (int)m_Formation->m_Slots.size() + 1;
    for (int index = 1; index <= last; ++index)
    {
        if (reader->IsValueEmpty((unsigned int)index))
            continue;
        FixedString<0x30> name;
        name = reader->GetValueString((unsigned int)index);
        m_MemberNames.push_back(name);
    }
}

// 06f25110 (shared with MakeNewFormation, so FollowPlayer reports 0xf).
int CObjListFollowPlayer::GetType()
{
    return OBJLIST_MAKE_NEW_FORMATION;
}

// FUN_06f28d70 (RemoveFromFormation = FUN_06f67090).
bool CObjListBreakFormation::Execute(CContentShipBase* ship)
{
    RemoveFromFormation(ship);
    ship->AdvanceDirective();
    return true;
}

// 06f25120.
int CObjListBreakFormation::GetType()
{
    return OBJLIST_BREAK_FORMATION;
}

// FUN_06f28d90 (CancelDirectives = FUN_06f57740).
bool CObjListCancelObjective::Execute(CContentShipBase* ship)
{
    if (ship->GetFormationID() == NO_FORMATION_ID)
        ship->CancelDirectives();
    else
        RemoveFromFormation(ship);
    ship->AdvanceDirective();
    return true;
}

// 06f25130.
int CObjListCancelObjective::GetType()
{
    return OBJLIST_CANCEL_OBJECTIVE;
}

// ---------------------------------------------------------------------------------------
// 0x13 Dock, 0x14 InstantTradelane, 0x15 Launch
// ---------------------------------------------------------------------------------------

// Inlined in factory case 0x13.
CObjListDock::CObjListDock()
{
    m_ObjectName.Clear();
}

// FUN_06f27660. A name that does not resolve finishes the directive.
bool CObjListDock::Execute(CContentShipBase* ship)
{
    if (m_ObjectName.length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_ObjectName);
        m_Op.m_TetherObjectID = (int32_t)id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    DefaultPriority(&m_Op, ship);
    return ship->SubmitDirective(&m_Op);
}

// LAB_06f27710.
void CObjListDock::Parse(INIReader* reader)
{
    m_Op.m_DockObjectID = pub::GetNicknameID(reader->GetValueString(0));
    if (reader->IsValueEmpty(1))
    {
        m_Op.m_NextRingID = 0;
        return;
    }
    if (_stricmp(reader->GetValueString(1), "NONE") == 0)
        m_Op.m_NextRingID = 0;
    else
        m_Op.m_NextRingID = (int32_t)pub::GetNicknameID(reader->GetValueString(1));
    if (reader->IsValueEmpty(2))
        return;
    m_ObjectName = reader->GetValueString(2);
    m_Op.m_TetherNearRange = (float)reader->GetValueInt(3);
    m_Op.m_TetherFarRange = (float)reader->GetValueInt(4);
}

// 06f250a0.
int CObjListDock::GetType()
{
    return OBJLIST_DOCK;
}

// FUN_06f276f0.
void CObjListDock::SetTarget(unsigned int const* dockObjectID, unsigned int const* nextRingID)
{
    m_Op.m_DockObjectID = *dockObjectID;
    m_Op.m_NextRingID = (int32_t)(*nextRingID);
}

// LAB_06f27830. Retail calls vtbl +4 and drops the result.
bool CObjListInstantTradelane::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    DefaultPriority(&m_Op, ship);
    return ship->SubmitDirective(&m_Op);
}

// LAB_06f278a0.
void CObjListInstantTradelane::Parse(INIReader* reader)
{
    m_Op.m_TradeLaneID = pub::GetNicknameID(reader->GetValueString(0));
    if (reader->IsValueEmpty(1))
    {
        m_Op.m_ExitRingID = 0;
        return;
    }
    m_Op.m_ExitRingID = (int32_t)pub::GetNicknameID(reader->GetValueString(1));
}

// 06f250a0 (Dock's body, so InstantTradelane reports 0x13).
int CObjListInstantTradelane::GetType()
{
    return OBJLIST_DOCK;
}

// FUN_06f27870.
void CObjListInstantTradelane::SetLane(unsigned int const* tradeLaneID, float offset,
                                       unsigned int const* nextRingID)
{
    m_Op.m_TradeLaneID = *tradeLaneID;
    m_Op.m_ExitRingID = (int32_t)(*nextRingID);
    // The op declares +0x14 as an integer; the offset's float bits are stored.
    m_Op.m_LaneSpeed = BitCast<int32_t>(offset);
}

// LAB_06f27970. Retail calls vtbl +4 and drops the result. Without a launch object (or dock
// index -1) GetShipDockingTarget (FUN_06f6eca0) picks one. SetDockEquipment = FUN_06f6dff0.
bool CObjListLaunch::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    if (m_Op.m_DockPortIndex == -1 || m_Op.m_LaunchObjectID == 0)
    {
        unsigned int shipID = ship->GetSpaceObjID();
        unsigned int terminalType = (unsigned int)m_Op.m_TerminalType;
        if (!GetShipDockingTarget(&shipID, &m_Op.m_LaunchObjectID, &m_Op.m_DockPortIndex, &terminalType))
            return false;
        m_Op.m_TerminalType = (int32_t)terminalType;
    }
    DefaultPriority(&m_Op, ship);
    SetDockEquipment(ship->GetSpaceObjID(), false, false, nullptr);
    return ship->SubmitDirective(&m_Op);
}

// LAB_06f27a40. An unknown terminal type leaves TerminalType.
void CObjListLaunch::Parse(INIReader* reader)
{
    m_Op.m_LaunchObjectID = pub::GetNicknameID(reader->GetValueString(0));
    m_Op.m_DockPortIndex = reader->GetValueInt(1);
    char const* kind = reader->GetValueString(2);
    if (_stricmp(kind, "NONE") == 0)
        m_Op.m_TerminalType = TERM_NONE;
    else if (_stricmp(kind, "BERTH") == 0)
        m_Op.m_TerminalType = TERM_BERTH;
    else if (_stricmp(kind, "PAD") == 0)
        m_Op.m_TerminalType = TERM_PAD;
    else if (_stricmp(kind, "MOOR_SMALL") == 0)
        m_Op.m_TerminalType = TERM_MOOR_SMALL;
    else if (_stricmp(kind, "MOOR_MEDIUM") == 0)
        m_Op.m_TerminalType = TERM_MOOR_MEDIUM;
    else if (_stricmp(kind, "MOOR_LARGE") == 0)
        m_Op.m_TerminalType = TERM_MOOR_LARGE;
    else if (_stricmp(kind, "RING") == 0)
        m_Op.m_TerminalType = TERM_RING;
    else if (_stricmp(kind, "JUMP_GATE") == 0)
        m_Op.m_TerminalType = TERM_JUMP;
}

// 06f25090.
int CObjListLaunch::GetType()
{
    return OBJLIST_LAUNCH;
}

// FUN_06f27a10.
void CObjListLaunch::SetLaunch(unsigned int const* launchObjectID, int dockIndex, int terminalType)
{
    m_Op.m_LaunchObjectID = *launchObjectID;
    m_Op.m_DockPortIndex = dockIndex;
    m_Op.m_TerminalType = terminalType;
}

// ---------------------------------------------------------------------------------------
// 0x16 WaitForPlayerManeuver, 0x19 TractorBeam
// ---------------------------------------------------------------------------------------

// FUN_06f25140.
CObjListWaitForPlayerManeuver::CObjListWaitForPlayerManeuver()
{
    m_BehaviorName[0] = '\0';
}

// LAB_06f27b80. Retail calls vtbl +4 and drops the result. No player: the directive stays
// current. A player in formation behaviour (10) in the ship's formation (+0x154) finishes it;
// the player state (FUN_06f49bc0) is not null-checked.
bool CObjListWaitForPlayerManeuver::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    FixedString<0x30> playerName;
    playerName = "Player";
    unsigned int playerID = FindTargetID(ship, &playerName);
    if (playerID == 0)
        return true;
    if (pub::AI::GetBehaviorID(playerID) == BEHAVIOR_FORMATION)
    {
        CContentPlayerShip* playerShip = FindContentPlayerStateByShip(&playerID)->GetShipObject();
        if (playerShip != nullptr && ship->GetFormationID() == playerShip->GetFormationID())
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    DefaultPriority(&m_Op, ship);
    return ship->SubmitDirective(&m_Op);
}

// FUN_06f27c80. Retail (06f27c80) copies with an unbounded strcpy into the 0x20-byte
// m_BehaviorName, past the end of the object for 32 or more characters; the port stops at 31.
void CObjListWaitForPlayerManeuver::Parse(INIReader* reader)
{
    strncpy(m_BehaviorName, reader->GetValueString(0), sizeof(m_BehaviorName) - 1);
    m_BehaviorName[sizeof(m_BehaviorName) - 1] = '\0';
    m_Op.m_BehaviorName = m_BehaviorName;
}

// 06f251a0.
int CObjListWaitForPlayerManeuver::GetType()
{
    return OBJLIST_WAIT_FOR_PLAYER_MANEUVER;
}

// LAB_06f28dd0: no priority default here.
bool CObjListTractorBeam::Execute(CContentShipBase* ship)
{
    return ship->SubmitDirective(&m_Op);
}

// 06eea870.
int CObjListTractorBeam::GetType()
{
    return OBJLIST_TRACTOR_BEAM;
}

// FUN_06f28df0.
void CObjListTractorBeam::SetTarget(unsigned int targetID, bool field10)
{
    m_Op.m_TargetID = targetID;
    m_Op.m_Field10 = field10 ? 1 : 0;
}
