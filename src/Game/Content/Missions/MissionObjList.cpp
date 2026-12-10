// Implementation of the [ObjList] directives declared in MissionObjList.h: the loader, the
// factory, and Parse / Execute / Save of every directive class.
//
// Retail: Content.dll.

#include "MissionObjList.h"

#include "NPCs/ContentShipBase.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/DockQueues.h"
#include "Encounters/Formations.h"
#include "NPCs/ContentNpcShip.h"
#include "SpaceSupport/NpcShipEventList.h"
#include "Core/ContentRef.h"
#include "Universe/SystemInfo.h"
#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Common/DirectiveOps.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Port/BitCast.h"

#include <cstring>

// Helpers local to this file.
namespace
{
    // Seconds an NPC ship's comms stay muted after a goto / guide / follow starts.
    constexpr float DIRECTIVE_COMM_MUTE_TIME = 10.0f;
    // An ObjList Follow distance value that asks for DEFAULT_FOLLOW_DISTANCE.
    constexpr float FOLLOW_DISTANCE_USE_DEFAULT = -1.0f;
    constexpr float DEFAULT_FOLLOW_DISTANCE = 2500.0f;
    // Tether ranges of the goto parameters SetGuide builds.
    constexpr float GUIDE_TETHER_NEAR_RANGE = 200.0f;
    constexpr float GUIDE_TETHER_FAR_RANGE = 500.0f;
    // Follow distance of ObjList FollowPlayer.
    constexpr float FOLLOW_PLAYER_DISTANCE = 1000.0f;

    // The objects in a system's space-object list are NPC ships.
    CContentNpcShip* AsNpcShip(CContentSpaceObj* object)
    {
        return static_cast<CContentNpcShip*>(object);
    }

    // The id of the named object in the ship's system; 0 without a system.
    unsigned int FindTargetID(CContentShipBase* ship, FixedString<0x30> const* name)
    {
        CSystemInfo* system = ship->GetSystem();
        if (system == nullptr)
            return 0;
        return system->FindObjectIDByName(name, ship->GetControllerID());
    }

    // An op without a priority takes the ship's.
    void DefaultPriority(pub::AI::CBaseOp* op, CContentShipBase* ship)
    {
        if (op->Priority == 0)
            op->Priority = (uint32_t)ship->GetPriority();
    }

    // Before a goto / guide / follow, mutes the comms of an NPC ship for
    // DIRECTIVE_COMM_MUTE_TIME unless it is a space-pop ship or already muted.
    void MuteNpcShip(CContentShipBase* ship)
    {
        if (!ship->IsNpcShip())
            return;
        CContentNpcShip* npcShip = static_cast<CContentNpcShip*>(ship);
        if (npcShip->IsSpacePopShip())
            return;
        if (npcShip->IsCommMuted())
            return;
        g_NpcShipEvents.StartTimer(npcShip, DIRECTIVE_COMM_MUTE_TIME);
    }

    // Submits the op to the ship's formation mates (Avoidance and the zone directives): every
    // other object of the ship's system with the same formation id (none when the ship has
    // NO_FORMATION_ID).
    void SubmitStateToFormation(CContentShipBase* ship, pub::AI::CBaseOp* op)
    {
        CSystemInfo* system = ship->GetSystem();
        if (system == nullptr)
            return;
        for (std::list<CContentSpaceObj*>::const_iterator it = system->GetSpaceObjs().begin();
             it != system->GetSpaceObjs().end(); ++it)
        {
            CContentNpcShip* other = AsNpcShip(*it);
            if (other->SpaceObjID == ship->SpaceObjID)
                continue;
            if (ship->GetFormationID() == NO_FORMATION_ID)
                continue;
            if (other->GetFormationID() != ship->GetFormationID())
                continue;
            pub::AI::SubmitState(other->SpaceObjID, op);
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

// Retail: 0x06f24870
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
        char const* Key;
        int Type;
    };

    // The directive keys LoadObjList tests, in the original order.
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

// "system" and unknown keys are skipped. Name is clamped to 0xff. The list
// holds the one reference left once the creation reference is released.
// Retail: 0x06f25260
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
            if (reader->IsValue(g_ObjListKeys[index].Key))
            {
                type = g_ObjListKeys[index].Type;
                break;
            }
        }
        if (type < 0)
            continue;

        // The creation reference lives in a local handle; the list takes its own reference.
        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(type, &directive.Pointer);
        directive->SetName(reader->GetLinePtr());
        directive->Parse(reader);
        list->push_back(directive);
        directive->AddRef();
    }
}

// ---------------------------------------------------------------------------------------
// 0 Avoidance
// ---------------------------------------------------------------------------------------

// Retail: 0x06f25f60
bool CObjListAvoidance::Execute(CContentShipBase* ship)
{
    pub::AI::SubmitState(ship->SpaceObjID, &m_Op);
    SubmitStateToFormation(ship, &m_Op);
    ship->AdvanceDirective();
    return true;
}

// Retail: 0x06f25fe0
void CObjListAvoidance::Parse(INIReader* reader)
{
    m_Op.FlagID = 0;
    m_Op.Enabled = _stricmp(reader->GetValueString(0), "true") == 0 ? 1 : 0;
}

// Retail: 0x06ea1450
int CObjListAvoidance::GetType()
{
    return OBJLIST_AVOIDANCE;
}

// Retail: 0x06f26020
void CObjListAvoidance::SetAvoidance(bool avoid)
{
    m_Op.FlagID = 0;
    m_Op.Enabled = avoid ? 1 : 0;
}

// ---------------------------------------------------------------------------------------
// 1 Delay, 2 Idle
// ---------------------------------------------------------------------------------------

// Retail: 0x06f27900
bool CObjListDelay::Execute(CContentShipBase* ship)
{
    DefaultPriority(&Op, ship);
    return ship->SubmitDirective(&Op);
}

// Retail: 0x06f27950
void CObjListDelay::Parse(INIReader* reader)
{
    Op.DelaySeconds = reader->GetValueFloat(0);
}

// Retail: 0x06ee9e10
int CObjListDelay::GetType()
{
    return OBJLIST_DELAY;
}

// Retail: 0x06f27940
void CObjListDelay::SetDelay(float seconds)
{
    Op.DelaySeconds = seconds;
}

// Same body as CObjListDelay::Execute.
// Retail: 0x06f27900
bool CObjListIdle::Execute(CContentShipBase* ship)
{
    DefaultPriority(&m_Op, ship);
    return ship->SubmitDirective(&m_Op);
}

// Retail: 0x06ee9660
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
    // The Execute of CObjListGotoSpline and CObjListGotoVec. An object name that does not
    // resolve finishes the directive.
    bool ExecuteGotoToObject(CContentShipBase* ship, pub::AI::CDirectiveGotoOp* op,
                             FixedString<0x30> const* objectName)
    {
        if (objectName->Length != 0)
        {
            unsigned int id = FindTargetID(ship, objectName);
            op->TetherObjectID = id;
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

CObjListGotoShip::CObjListGotoShip()
{
    m_TargetName.Clear();
    m_ObjectName.Clear();
}

// A name that does not resolve finishes the directive.
// Retail: 0x06f26040
bool CObjListGotoShip::Execute(CContentShipBase* ship)
{
    if (m_TargetName.Length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_TargetName);
        Op.TargetID = (int32_t)id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    if (m_ObjectName.Length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_ObjectName);
        Op.TetherObjectID = id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    DefaultPriority(&Op, ship);
    MuteNpcShip(ship);
    return ship->SubmitDirective(&Op);
}

// Retail: 0x06f26190
void CObjListGotoShip::Parse(INIReader* reader)
{
    m_FailTextID = 1;
    ParseGotoKind(reader->GetValueString(0), &Op.GotoNoCruise, &Op.GotoCruise);
    Op.GotoKind = GOTO_KIND_OBJECT;
    m_TargetName = reader->GetValueString(1);
    Op.ArrivalRange = reader->GetValueFloat(2);
    Op.FlyThrough = _stricmp(reader->GetValueString(3), "true") == 0 ? 1 : 0;
    if (!reader->IsValueEmpty(4))
        Op.MaxSpeed = (float)reader->GetValueInt(4);
    if (reader->IsValueEmpty(5))
        return;
    m_ObjectName = reader->GetValueString(5);
    Op.TetherNearRange = (float)reader->GetValueInt(6);
    Op.TetherFarRange = (float)reader->GetValueInt(7);
    if (!reader->IsValueEmpty(8))
        Op.TetherCruiseRatio = BitCast<uint32_t>((float)reader->GetValueFloat(8));
    if (!reader->IsValueEmpty(9))
        m_FailTextID = reader->GetValueInt(9);
}

// Retail: 0x06f5e540
int CObjListGotoShip::GetType()
{
    return OBJLIST_GOTO_SHIP;
}

// Retail: 0x06f26150
void CObjListGotoShip::SetTarget(unsigned int const* targetID, float range, float maxSpeed)
{
    Op.GotoKind = GOTO_KIND_OBJECT;
    Op.TargetID = (int32_t)(*targetID);
    Op.FlyThrough = 0;
    Op.ArrivalRange = range;
    Op.MaxSpeed = maxSpeed;
}

CObjListGotoSpline::CObjListGotoSpline()
{
    m_ObjectName.Clear();
}

// Retail: 0x06f263a0
bool CObjListGotoSpline::Execute(CContentShipBase* ship)
{
    return ExecuteGotoToObject(ship, &m_Op, &m_ObjectName);
}

// Values 1-12 are the spline points P0 to P3; the arrival range is read as a float here.
// Retail: 0x06f26e60
void CObjListGotoSpline::Parse(INIReader* reader)
{
    m_FailTextID = 1;
    ParseGotoKind(reader->GetValueString(0), &m_Op.GotoNoCruise, &m_Op.GotoCruise);
    m_Op.GotoKind = GOTO_KIND_SPLINE;

    // CDirectiveGotoOp declares the spline points and TetherCruiseRatio as integers; the
    // float's bits are stored.
    m_Op.SplineP0X = BitCast<uint32_t>((float)reader->GetValueFloat(1));
    m_Op.SplineP0Y = BitCast<uint32_t>((float)reader->GetValueFloat(2));
    m_Op.SplineP0Z = BitCast<uint32_t>((float)reader->GetValueFloat(3));
    m_Op.SplineP1X = BitCast<uint32_t>((float)reader->GetValueFloat(4));
    m_Op.SplineP1Y = BitCast<uint32_t>((float)reader->GetValueFloat(5));
    m_Op.SplineP1Z = BitCast<uint32_t>((float)reader->GetValueFloat(6));
    m_Op.SplineP2X = BitCast<uint32_t>((float)reader->GetValueFloat(7));
    m_Op.SplineP2Y = BitCast<uint32_t>((float)reader->GetValueFloat(8));
    m_Op.SplineP2Z = BitCast<uint32_t>((float)reader->GetValueFloat(9));
    m_Op.SplineP3X = BitCast<uint32_t>((float)reader->GetValueFloat(10));
    m_Op.SplineP3Y = BitCast<uint32_t>((float)reader->GetValueFloat(11));
    m_Op.SplineP3Z = BitCast<uint32_t>((float)reader->GetValueFloat(12));

    m_Op.ArrivalRange = reader->GetValueFloat(13);
    m_Op.FlyThrough = reader->GetValueBool(14) ? 1 : 0;
    if (!reader->IsValueEmpty(15))
        m_Op.MaxSpeed = (float)reader->GetValueInt(15);
    if (reader->IsValueEmpty(16))
        return;
    m_ObjectName = reader->GetValueString(16);
    m_Op.TetherNearRange = (float)reader->GetValueInt(17);
    m_Op.TetherFarRange = (float)reader->GetValueInt(18);
    if (!reader->IsValueEmpty(19))
        m_Op.TetherCruiseRatio = BitCast<uint32_t>((float)reader->GetValueFloat(19));
    if (!reader->IsValueEmpty(20))
        m_FailTextID = reader->GetValueInt(20);
}

// Retail: 0x06f25080
int CObjListGotoSpline::GetType()
{
    return OBJLIST_GOTO_SPLINE;
}

CObjListGotoVec::CObjListGotoVec()
{
    ObjectName.Clear();
}

// Retail: 0x06f263a0
bool CObjListGotoVec::Execute(CContentShipBase* ship)
{
    return ExecuteGotoToObject(ship, &Op, &ObjectName);
}

// The point and the arrival range are read as ints.
// Retail: 0x06f264d0
void CObjListGotoVec::Parse(INIReader* reader)
{
    FailTextID = 1;
    ParseGotoKind(reader->GetValueString(0), &Op.GotoNoCruise, &Op.GotoCruise);
    Op.GotoKind = GOTO_KIND_POINT;
    Op.Destination = {(float)reader->GetValueInt(1),
                      (float)reader->GetValueInt(2),
                      (float)reader->GetValueInt(3)};
    Op.ArrivalRange = (float)reader->GetValueInt(4);
    Op.FlyThrough = reader->GetValueBool(5) ? 1 : 0;
    if (!reader->IsValueEmpty(6))
        Op.MaxSpeed = (float)reader->GetValueInt(6);
    if (reader->IsValueEmpty(7))
        return;
    ObjectName = reader->GetValueString(7);
    Op.TetherNearRange = (float)reader->GetValueInt(8);
    Op.TetherFarRange = (float)reader->GetValueInt(9);
    if (!reader->IsValueEmpty(10))
        Op.TetherCruiseRatio = BitCast<uint32_t>((float)reader->GetValueFloat(10));
    if (!reader->IsValueEmpty(11))
        FailTextID = reader->GetValueInt(11);
}

// Retail: 0x06ee99a0
int CObjListGotoVec::GetType()
{
    return OBJLIST_GOTO_VEC;
}

// Retail: 0x06f26460
void CObjListGotoVec::SetDestination(Vector const* destination, float range, float maxSpeed,
                                     unsigned int objectID, bool noCruise, bool cruise)
{
    Op.GotoKind = GOTO_KIND_POINT;
    Op.Destination = *destination;
    Op.ArrivalRange = range;
    Op.MaxSpeed = maxSpeed;
    Op.FlyThrough = 0;
    Op.GotoCruise = cruise ? 1 : 0;
    if ((objectID & ID_VALUE_MASK) != 0)
        Op.TetherObjectID = objectID;
    Op.GotoNoCruise = noCruise ? 1 : 0;
}

// ---------------------------------------------------------------------------------------
// 6 Trail, 7 Follow
// ---------------------------------------------------------------------------------------

CObjListTrail::CObjListTrail()
{
    m_TargetName.Clear();
}

// Calls IsNpcShip() and drops the result, as in the original. A name that does not resolve
// finishes the directive.
// Retail: 0x06f27520
bool CObjListTrail::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    if (m_TargetName.Length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_TargetName);
        m_Op.TargetID = id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    DefaultPriority(&m_Op, ship);
    return ship->SubmitDirective(&m_Op);
}

// Retail: 0x06f275d0
void CObjListTrail::Parse(INIReader* reader)
{
    m_TargetName = reader->GetValueString(0);
    m_Op.TrailDistance = (float)reader->GetValueInt(1);
}

// Retail: 0x06f250c0
int CObjListTrail::GetType()
{
    return OBJLIST_TRAIL;
}

// Retail: 0x06f275b0
void CObjListTrail::SetTarget(unsigned int const* targetID, float distance)
{
    m_Op.TargetID = *targetID;
    m_Op.TrailDistance = distance;
}

CObjListFollow::CObjListFollow()
{
    m_TargetName.Clear();
}

// A name that does not resolve finishes the directive.
// Retail: 0x06f27340
bool CObjListFollow::Execute(CContentShipBase* ship)
{
    if (m_TargetName.Length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_TargetName);
        m_Op.TargetID = id;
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

// The follow distance is read as an int; exactly FOLLOW_DISTANCE_USE_DEFAULT (-1) becomes
// DEFAULT_FOLLOW_DISTANCE.
// Retail: 0x06f27400
void CObjListFollow::Parse(INIReader* reader)
{
    m_FailTextID = 1;
    m_TargetName = reader->GetValueString(0);
    m_Op.FollowDistance = (float)reader->GetValueInt(1);
    if (m_Op.FollowDistance == FOLLOW_DISTANCE_USE_DEFAULT)
        m_Op.FollowDistance = DEFAULT_FOLLOW_DISTANCE;
    if (!reader->IsValueEmpty(2))
    {
        m_Op.FollowOffsetX = (float)reader->GetValueInt(2);
        m_Op.FollowOffsetY = (float)reader->GetValueInt(3);
        m_Op.FollowOffsetZ = (float)reader->GetValueInt(4);
    }
    if (!reader->IsValueEmpty(5))
        m_Op.EngageRange = (float)reader->GetValueInt(5);
}

// Retail: 0x06f250d0
int CObjListFollow::GetType()
{
    return OBJLIST_FOLLOW;
}

// ---------------------------------------------------------------------------------------
// 8 Guide, 9 GuideShip
// ---------------------------------------------------------------------------------------

CObjListGuide::CObjListGuide()
{
    m_TargetName.Clear();
}

// Calls IsNpcShip() and drops the result, as in the original. A name that does not resolve
// finishes the directive.
// Retail: 0x06f266a0
bool CObjListGuide::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    if (m_TargetName.Length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_TargetName);
        m_Op.GotoParams.TetherObjectID = id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    m_Op.FollowParams.TargetID = m_Op.GotoParams.TetherObjectID;
    DefaultPriority(&m_Op, ship);
    MuteNpcShip(ship);
    return ship->SubmitDirective(&m_Op);
}

// Retail: 0x06f26810
void CObjListGuide::Parse(INIReader* reader)
{
    m_FailTextID = 1;
    m_TargetName = reader->GetValueString(0);
    m_Op.FollowParams.FollowOffsetX = (float)reader->GetValueInt(1);
    m_Op.FollowParams.FollowOffsetY = (float)reader->GetValueInt(2);
    m_Op.FollowParams.FollowOffsetZ = (float)reader->GetValueInt(3);
    m_Op.GotoParams.GotoKind = GOTO_KIND_POINT;
    ParseGotoKind(reader->GetValueString(4), &m_Op.GotoParams.GotoNoCruise, &m_Op.GotoParams.GotoCruise);
    m_Op.GotoParams.Destination = {(float)reader->GetValueInt(5),
                                 (float)reader->GetValueInt(6),
                                 (float)reader->GetValueInt(7)};
    m_Op.GotoParams.ArrivalRange = (float)reader->GetValueInt(8);
    m_Op.GotoParams.FlyThrough = reader->GetValueBool(9) ? 1 : 0;
    m_Op.GotoParams.MaxSpeed = (float)reader->GetValueInt(10);
    m_Op.GotoParams.TetherNearRange = (float)reader->GetValueInt(11);
    m_Op.GotoParams.TetherFarRange = (float)reader->GetValueInt(12);
    if (!reader->IsValueEmpty(13))
        m_Op.StartFollowing = reader->GetValueBool(13) ? 1 : 0;
    if (!reader->IsValueEmpty(14))
        m_Op.FieldAC = reader->GetValueInt(14);
    if (!reader->IsValueEmpty(15))
        m_Op.SampleInterval = reader->GetValueFloat(15);
    if (!reader->IsValueEmpty(16))
        m_Op.ProgressHighThreshold = reader->GetValueFloat(16);
    if (!reader->IsValueEmpty(17))
        m_Op.ProgressLowThreshold = reader->GetValueFloat(17);
    if (!reader->IsValueEmpty(18))
        m_Op.CourseAngleThreshold = reader->GetValueFloat(18);
    if (!reader->IsValueEmpty(19))
        m_FailTextID = reader->GetValueInt(19);
}

// Retail: 0x06ee99a0
int CObjListGuide::GetType()
{
    return OBJLIST_GOTO_VEC;
}

// Retail: 0x06f26770
void CObjListGuide::SetGuide(unsigned int const* targetID, Vector const* followOffset,
                             Vector const* destination, float range, bool noCruise,
                             bool cruise, bool startFollowing, bool flyThrough)
{
    m_Op.GotoParams.GotoKind = GOTO_KIND_POINT;
    m_Op.GotoParams.Destination = *destination;
    m_Op.GotoParams.FlyThrough = flyThrough ? 1 : 0;
    m_Op.GotoParams.ArrivalRange = range;
    m_Op.GotoParams.TetherObjectID = *targetID;
    m_Op.GotoParams.GotoNoCruise = noCruise ? 1 : 0;
    m_Op.GotoParams.GotoCruise = cruise ? 1 : 0;
    m_Op.GotoParams.TetherNearRange = GUIDE_TETHER_NEAR_RANGE;
    m_Op.GotoParams.TetherFarRange = GUIDE_TETHER_FAR_RANGE;
    m_Op.FollowParams.TargetID = *targetID;
    m_Op.FollowParams.FollowOffsetX = followOffset->x;
    m_Op.FollowParams.FollowOffsetY = followOffset->y;
    m_Op.FollowParams.FollowOffsetZ = followOffset->z;
    m_Op.StartFollowing = startFollowing ? 1 : 0;
}

CObjListGuideShip::CObjListGuideShip()
{
    m_ObjectName.Clear();
    m_TargetName.Clear();
}

// Calls IsNpcShip() and drops the result, as in the original. No Length test here: an empty
// name resolves to 0 and finishes the directive. The GetLocation result is never read.
// Retail: 0x06f26a90
bool CObjListGuideShip::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    unsigned int targetID = FindTargetID(ship, &m_TargetName);
    m_Op.GotoParams.TetherObjectID = targetID;
    if ((targetID & ID_VALUE_MASK) == 0)
    {
        ship->AdvanceDirective();
        return true;
    }
    unsigned int objectID = FindTargetID(ship, &m_ObjectName);
    m_Op.GotoParams.TargetID = (int32_t)objectID;
    if ((objectID & ID_VALUE_MASK) == 0)
    {
        ship->AdvanceDirective();
        return true;
    }
    m_Op.FollowParams.TargetID = m_Op.GotoParams.TetherObjectID;
    DefaultPriority(&m_Op, ship);
    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation((unsigned int)m_Op.GotoParams.TargetID, position,
                               orientation);
    MuteNpcShip(ship);
    return ship->SubmitDirective(&m_Op);
}

// Retail: 0x06f26bb0
void CObjListGuideShip::Parse(INIReader* reader)
{
    m_FailTextID = 1;
    m_TargetName = reader->GetValueString(0);
    m_Op.FollowParams.FollowOffsetX = (float)reader->GetValueInt(1);
    m_Op.FollowParams.FollowOffsetY = (float)reader->GetValueInt(2);
    m_Op.FollowParams.FollowOffsetZ = (float)reader->GetValueInt(3);
    m_Op.GotoParams.GotoKind = GOTO_KIND_OBJECT;
    ParseGotoKind(reader->GetValueString(4), &m_Op.GotoParams.GotoNoCruise, &m_Op.GotoParams.GotoCruise);
    m_ObjectName = reader->GetValueString(5);
    m_Op.GotoParams.ArrivalRange = (float)reader->GetValueInt(6);
    m_Op.GotoParams.FlyThrough = reader->GetValueBool(7) ? 1 : 0;
    m_Op.GotoParams.MaxSpeed = (float)reader->GetValueInt(8);
    m_Op.GotoParams.TetherNearRange = (float)reader->GetValueInt(9);
    m_Op.GotoParams.TetherFarRange = (float)reader->GetValueInt(10);
    if (!reader->IsValueEmpty(11))
        m_Op.StartFollowing = reader->GetValueBool(11) ? 1 : 0;
    if (!reader->IsValueEmpty(12))
        m_Op.FieldAC = reader->GetValueInt(12);
    if (!reader->IsValueEmpty(13))
        m_Op.SampleInterval = reader->GetValueFloat(13);
    if (!reader->IsValueEmpty(14))
        m_Op.ProgressHighThreshold = reader->GetValueFloat(14);
    if (!reader->IsValueEmpty(15))
        m_Op.ProgressLowThreshold = reader->GetValueFloat(15);
    if (!reader->IsValueEmpty(16))
        m_Op.CourseAngleThreshold = reader->GetValueFloat(16);
    if (!reader->IsValueEmpty(17))
        m_FailTextID = reader->GetValueInt(17);
}

// Retail: 0x06ee99a0
int CObjListGuideShip::GetType()
{
    return OBJLIST_GOTO_VEC;
}

// ---------------------------------------------------------------------------------------
// 0xa Face
// ---------------------------------------------------------------------------------------

CObjListFace::CObjListFace()
{
    m_TargetName.Clear();
}

// Calls IsNpcShip() and drops the result, as in the original. A name that does not resolve
// finishes the directive.
// Retail: 0x06f27150
bool CObjListFace::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    if (m_Op.Mode == FACE_KIND_OBJECT && m_TargetName.Length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_TargetName);
        m_Op.TargetID = id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    DefaultPriority(&m_Op, ship);
    return ship->SubmitDirective(&m_Op);
}

// Any other mode name leaves Mode.
// Retail: 0x06f271f0
void CObjListFace::Parse(INIReader* reader)
{
    if (_stricmp(reader->GetValueString(0), "OBJECT") == 0)
        m_Op.Mode = FACE_KIND_OBJECT;
    else if (_stricmp(reader->GetValueString(0), "POINT") == 0)
        m_Op.Mode = FACE_KIND_POINT;

    if (m_Op.Mode == FACE_KIND_OBJECT)
    {
        m_TargetName = reader->GetValueString(1);
        if (!reader->IsValueEmpty(2))
            m_Op.KillEngine = reader->GetValueBool(2) ? 1 : 0;
        return;
    }
    if (m_Op.Mode != FACE_KIND_POINT)
        return;
    m_Op.FacePoint.x = reader->GetValueFloat(1);
    m_Op.FacePoint.y = reader->GetValueFloat(2);
    m_Op.FacePoint.z = reader->GetValueFloat(3);
    if (!reader->IsValueEmpty(4))
        m_Op.KillEngine = reader->GetValueBool(4) ? 1 : 0;
}

// Retail: 0x06f25070
int CObjListFace::GetType()
{
    return OBJLIST_FACE;
}

// ---------------------------------------------------------------------------------------
// 0xb SetLifeTime, 0xc SetPriority
// ---------------------------------------------------------------------------------------

// Sets Longevity and LifeTime of an NPC ship and of its formation mates. Calls IsNpcShip()
// twice and drops the first result, as in the original.
// Retail: 0x06f282e0
bool CObjListSetLifeTime::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    if (ship->IsNpcShip())
    {
        CContentNpcShip* npcShip = static_cast<CContentNpcShip*>(ship);
        npcShip->Longevity = (float)m_LifeTime;
        npcShip->LifeTime = (float)m_LifeTime;
    }
    CSystemInfo* system = ship->GetSystem();
    if (system != nullptr)
    {
        for (std::list<CContentSpaceObj*>::const_iterator it = system->GetSpaceObjs().begin();
             it != system->GetSpaceObjs().end(); ++it)
        {
            CContentNpcShip* other = AsNpcShip(*it);
            if (ship->SpaceObjID == other->SpaceObjID)
                continue;
            if (ship->GetFormationID() == NO_FORMATION_ID)
                continue;
            if (other->GetFormationID() != ship->GetFormationID())
                continue;
            other->Longevity = (float)m_LifeTime;
            other->LifeTime = (float)m_LifeTime;
        }
    }
    ship->AdvanceDirective();
    return true;
}

// Retail: 0x06f28390
void CObjListSetLifeTime::Parse(INIReader* reader)
{
    m_LifeTime = reader->GetValueInt(0);
}

// Retail: 0x06f250e0
int CObjListSetLifeTime::GetType()
{
    return OBJLIST_SET_LIFE_TIME;
}

// Retail: 0x06f28260
bool CObjListSetPriority::Execute(CContentShipBase* ship)
{
    ship->SetPriority(&m_Priority);
    ship->AdvanceDirective();
    return true;
}

// Retail: 0x06f28280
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

// Retail: 0x06f250b0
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
    // The Execute of CObjListStayInRange and CObjListStayOutOfRange. As in the original,
    // ZONE_BOX computes BoxMax - BoxMin into a local nothing reads. A name that does not
    // resolve finishes the directive.
    bool ExecuteZone(CContentShipBase* ship, pub::AI::CSetZoneBehaviorParams* op,
                     FixedString<0x30> const* objectName)
    {
        if (op->Mode == pub::AI::CSetZoneBehaviorParams::ZONE_BOX)
        {
            Vector const unused = SubtractVectors(op->BoxMax, op->BoxMin);
            (void)unused;
        }
        if (objectName->Length != 0)
        {
            unsigned int id = FindTargetID(ship, objectName);
            op->TargetID = id;
            if ((id & ID_VALUE_MASK) == 0)
            {
                ship->AdvanceDirective();
                return true;
            }
        }
        DefaultPriority(op, ship);
        pub::AI::SubmitState(ship->SpaceObjID, op);
        SubmitStateToFormation(ship, op);
        ship->AdvanceDirective();
        return true;
    }

    // The Parse of both zone directives after their first store of ZoneInvertMode: a box
    // (ZONE_BOX, BoxMin / BoxMax), then a sphere (ZONE_SPHERE) or a named object
    // (ZONE_OBJECT). The value after them, when present and false, sets
    // INVERT_CLEAR_USER_ZONE.
    void ParseZone(INIReader* reader, pub::AI::CSetZoneBehaviorParams* op,
                   FixedString<0x30>* objectName)
    {
        unsigned int index = 0;
        if (!reader->IsValueEmpty(5))
        {
            op->Mode = pub::AI::CSetZoneBehaviorParams::ZONE_BOX;
            op->BoxMin.x = reader->GetValueFloat(0);
            op->BoxMin.y = reader->GetValueFloat(1);
            op->BoxMin.z = reader->GetValueFloat(2);
            op->BoxMax.x = reader->GetValueFloat(3);
            op->BoxMax.y = reader->GetValueFloat(4);
            op->BoxMax.z = reader->GetValueFloat(5);
            index = 6;
        }
        // As in the original, the box is followed by the IsValueEmpty(3) test, not an else
        // branch, so value 3 decides the mode even after a box.
        if (!reader->IsValueEmpty(3))
        {
            op->Mode = pub::AI::CSetZoneBehaviorParams::ZONE_SPHERE;
            op->TargetPoint = {(float)reader->GetValueInt(index), (float)reader->GetValueInt(index + 1),
                               (float)reader->GetValueInt(index + 2)};
            op->Radius = (float)reader->GetValueInt(index + 3);
            index += 4;
        }
        else
        {
            op->Mode = pub::AI::CSetZoneBehaviorParams::ZONE_OBJECT;
            *objectName = reader->GetValueString(index);
            op->Radius = (float)reader->GetValueInt(index + 1);
            index += 2;
        }
        if (!reader->IsValueEmpty(index) && !reader->GetValueBool(index))
            op->ZoneInvertMode = pub::AI::CSetZoneBehaviorParams::INVERT_CLEAR_USER_ZONE;
    }
} // namespace

CObjListStayInRange::CObjListStayInRange()
{
    m_ObjectName.Clear();
}

// Retail: 0x06f27cb0
bool CObjListStayInRange::Execute(CContentShipBase* ship)
{
    return ExecuteZone(ship, &m_Op, &m_ObjectName);
}

// Retail: 0x06f27df0
void CObjListStayInRange::Parse(INIReader* reader)
{
    m_Op.ZoneInvertMode = pub::AI::CSetZoneBehaviorParams::INVERT_NORMAL;
    ParseZone(reader, &m_Op, &m_ObjectName);
}

// Retail: 0x06f250f0
int CObjListStayInRange::GetType()
{
    return OBJLIST_STAY_IN_RANGE;
}

// Retail: 0x06f27db0
void CObjListStayInRange::SetSphere(Vector const* center, float radius)
{
    m_Op.TargetPoint = *center;
    m_Op.Radius = radius;
    m_Op.Mode = pub::AI::CSetZoneBehaviorParams::ZONE_SPHERE;
    m_Op.ZoneInvertMode = pub::AI::CSetZoneBehaviorParams::INVERT_NORMAL;
}

CObjListStayOutOfRange::CObjListStayOutOfRange()
{
    m_ObjectName.Clear();
}

// Retail: 0x06f27fa0
bool CObjListStayOutOfRange::Execute(CContentShipBase* ship)
{
    return ExecuteZone(ship, &m_Op, &m_ObjectName);
}

// Retail: 0x06f280a0
void CObjListStayOutOfRange::Parse(INIReader* reader)
{
    m_Op.ZoneInvertMode = pub::AI::CSetZoneBehaviorParams::INVERT_INVERTED;
    ParseZone(reader, &m_Op, &m_ObjectName);
}

// Retail: 0x06f25100
int CObjListStayOutOfRange::GetType()
{
    return OBJLIST_STAY_OUT_OF_RANGE;
}

// ---------------------------------------------------------------------------------------
// 0xf MakeNewFormation, 0x10 FollowPlayer, 0x11 BreakFormation, 0x12 CancelObjective
// ---------------------------------------------------------------------------------------

// Calls IsNpcShip() and drops the result, as in the original.
// Retail: 0x06f283b0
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
            CContentSpaceObj* object = system->FindSpaceObjByNickname(it->Data);
            if (object == nullptr || ship == nullptr)
                continue;
            if (object->SpaceObjID == ship->SpaceObjID)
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

// The two slot counts are dropped, as in the original. "Player" is appended to the names
// like any other.
// Retail: 0x06f28560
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

// Retail: 0x06f25110
int CObjListMakeNewFormation::GetType()
{
    return OBJLIST_MAKE_NEW_FORMATION;
}

// As in the original, calls IsNpcShip() and drops the result, and builds a local list holding
// only the ship that nothing reads. The leader slot is the last slot when IsPlayerSlot says it
// is the player's (no range check: an empty formation reads slot -1), else -1. Neither
// m_Formation nor the ship's system is null-checked. Each member follows the ship at
// FOLLOW_PLAYER_DISTANCE with the offset slot(n) - slot(leader). Returns the last SubmitDirective result (true
// without members).
// Retail: 0x06f28840
bool CObjListFollowPlayer::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    bool result = true;
    std::list<CContentShipBase*> unusedShips;
    CSystemInfo* system = ship->GetSystem();
    unusedShips.push_back(ship);

    int slotCount = (int)m_Formation->Slots.size();
    int leaderSlot = -1;
    if (m_Formation->IsPlayerSlot(slotCount - 1))
        leaderSlot = slotCount - 1;

    unsigned int memberSlot = 0;
    for (std::vector<FixedString<0x30>>::iterator it = m_MemberNames.begin(); it != m_MemberNames.end();
         ++it)
    {
        CContentSpaceObj* object = system->FindSpaceObjByNickname(it->Data);
        if (object == nullptr || ship == nullptr)
            continue;
        if (object->SpaceObjID == ship->SpaceObjID)
            continue;
        CContentNpcShip* member = AsNpcShip(object);
        if (member->GetFormationSlot() != 0 && member->GetFormationID() != NO_FORMATION_ID)
            RemoveFromFormation(member);

        pub::AI::CDirectiveFollowOp followOp;
        followOp.TargetID = ship->SpaceObjID;
        followOp.FollowDistance = FOLLOW_PLAYER_DISTANCE;
        Vector leaderPosition = m_Formation->GetSlotPosition((unsigned int)leaderSlot);
        Vector memberPosition = m_Formation->GetSlotPosition(memberSlot);
        ++memberSlot;
        followOp.FollowOffsetX = memberPosition.x - leaderPosition.x;
        followOp.FollowOffsetY = memberPosition.y - leaderPosition.y;
        followOp.FollowOffsetZ = memberPosition.z - leaderPosition.z;

        member->CancelDirectives();
        DefaultPriority(&followOp, member);
        result = member->SubmitDirective(&followOp);
    }
    ship->AdvanceDirective();
    return result;
}

// Values 1 .. slot count + 1 that are present are appended to the names.
// Retail: 0x06f28ae0
void CObjListFollowPlayer::Parse(INIReader* reader)
{
    unsigned int formationID = CreateID(reader->GetValueString(0));
    m_Formation = FindFormation(&formationID);
    if (m_Formation == nullptr || m_Formation->Slots.empty())
        return;
    int last = (int)m_Formation->Slots.size() + 1;
    for (int index = 1; index <= last; ++index)
    {
        if (reader->IsValueEmpty((unsigned int)index))
            continue;
        FixedString<0x30> name;
        name = reader->GetValueString((unsigned int)index);
        m_MemberNames.push_back(name);
    }
}

// Same body as CObjListMakeNewFormation::GetType, so CObjListFollowPlayer reports
// OBJLIST_MAKE_NEW_FORMATION.
// Retail: 0x06f25110
int CObjListFollowPlayer::GetType()
{
    return OBJLIST_MAKE_NEW_FORMATION;
}

// Retail: 0x06f28d70
bool CObjListBreakFormation::Execute(CContentShipBase* ship)
{
    RemoveFromFormation(ship);
    ship->AdvanceDirective();
    return true;
}

// Retail: 0x06f25120
int CObjListBreakFormation::GetType()
{
    return OBJLIST_BREAK_FORMATION;
}

// Retail: 0x06f28d90
bool CObjListCancelObjective::Execute(CContentShipBase* ship)
{
    if (ship->GetFormationID() == NO_FORMATION_ID)
        ship->CancelDirectives();
    else
        RemoveFromFormation(ship);
    ship->AdvanceDirective();
    return true;
}

// Retail: 0x06f25130
int CObjListCancelObjective::GetType()
{
    return OBJLIST_CANCEL_OBJECTIVE;
}

// ---------------------------------------------------------------------------------------
// 0x13 Dock, 0x14 InstantTradelane, 0x15 Launch
// ---------------------------------------------------------------------------------------

CObjListDock::CObjListDock()
{
    m_ObjectName.Clear();
}

// A name that does not resolve finishes the directive.
// Retail: 0x06f27660
bool CObjListDock::Execute(CContentShipBase* ship)
{
    if (m_ObjectName.Length != 0)
    {
        unsigned int id = FindTargetID(ship, &m_ObjectName);
        Op.TetherObjectID = (int32_t)id;
        if ((id & ID_VALUE_MASK) == 0)
        {
            ship->AdvanceDirective();
            return true;
        }
    }
    DefaultPriority(&Op, ship);
    return ship->SubmitDirective(&Op);
}

// Retail: 0x06f27710
void CObjListDock::Parse(INIReader* reader)
{
    Op.DockObjectID = pub::GetNicknameID(reader->GetValueString(0));
    if (reader->IsValueEmpty(1))
    {
        Op.NextRingID = 0;
        return;
    }
    if (_stricmp(reader->GetValueString(1), "NONE") == 0)
        Op.NextRingID = 0;
    else
        Op.NextRingID = (int32_t)pub::GetNicknameID(reader->GetValueString(1));
    if (reader->IsValueEmpty(2))
        return;
    m_ObjectName = reader->GetValueString(2);
    Op.TetherNearRange = (float)reader->GetValueInt(3);
    Op.TetherFarRange = (float)reader->GetValueInt(4);
}

// Retail: 0x06f250a0
int CObjListDock::GetType()
{
    return OBJLIST_DOCK;
}

// Retail: 0x06f276f0
void CObjListDock::SetTarget(unsigned int const* dockObjectID, unsigned int const* nextRingID)
{
    Op.DockObjectID = *dockObjectID;
    Op.NextRingID = (int32_t)(*nextRingID);
}

// Calls IsNpcShip() and drops the result, as in the original.
// Retail: 0x06f27830
bool CObjListInstantTradelane::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    DefaultPriority(&Op, ship);
    return ship->SubmitDirective(&Op);
}

// Retail: 0x06f278a0
void CObjListInstantTradelane::Parse(INIReader* reader)
{
    Op.TradeLaneID = pub::GetNicknameID(reader->GetValueString(0));
    if (reader->IsValueEmpty(1))
    {
        Op.ExitRingID = 0;
        return;
    }
    Op.ExitRingID = (int32_t)pub::GetNicknameID(reader->GetValueString(1));
}

// Same body as CObjListDock::GetType, so CObjListInstantTradelane reports OBJLIST_DOCK.
// Retail: 0x06f250a0
int CObjListInstantTradelane::GetType()
{
    return OBJLIST_DOCK;
}

// Retail: 0x06f27870
void CObjListInstantTradelane::SetLane(unsigned int const* tradeLaneID, float offset,
                                       unsigned int const* nextRingID)
{
    Op.TradeLaneID = *tradeLaneID;
    Op.ExitRingID = (int32_t)(*nextRingID);
    // The op declares LaneSpeed as an integer; the offset's float bits are stored.
    Op.LaneSpeed = BitCast<int32_t>(offset);
}

// Calls IsNpcShip() and drops the result, as in the original. Without a launch object (or
// dock index -1) GetShipDockingTarget picks one.
// Retail: 0x06f27970
bool CObjListLaunch::Execute(CContentShipBase* ship)
{
    ship->IsNpcShip();
    if (m_Op.DockPortIndex == -1 || m_Op.LaunchObjectID == 0)
    {
        unsigned int shipID = ship->SpaceObjID;
        unsigned int terminalType = (unsigned int)m_Op.TerminalType;
        if (!GetShipDockingTarget(&shipID, &m_Op.LaunchObjectID, &m_Op.DockPortIndex, &terminalType))
            return false;
        m_Op.TerminalType = (int32_t)terminalType;
    }
    DefaultPriority(&m_Op, ship);
    SetDockEquipment(ship->SpaceObjID, false, false, nullptr);
    return ship->SubmitDirective(&m_Op);
}

// An unknown terminal type leaves TerminalType.
// Retail: 0x06f27a40
void CObjListLaunch::Parse(INIReader* reader)
{
    m_Op.LaunchObjectID = pub::GetNicknameID(reader->GetValueString(0));
    m_Op.DockPortIndex = reader->GetValueInt(1);
    char const* kind = reader->GetValueString(2);
    if (_stricmp(kind, "NONE") == 0)
        m_Op.TerminalType = TERM_NONE;
    else if (_stricmp(kind, "BERTH") == 0)
        m_Op.TerminalType = TERM_BERTH;
    else if (_stricmp(kind, "PAD") == 0)
        m_Op.TerminalType = TERM_PAD;
    else if (_stricmp(kind, "MOOR_SMALL") == 0)
        m_Op.TerminalType = TERM_MOOR_SMALL;
    else if (_stricmp(kind, "MOOR_MEDIUM") == 0)
        m_Op.TerminalType = TERM_MOOR_MEDIUM;
    else if (_stricmp(kind, "MOOR_LARGE") == 0)
        m_Op.TerminalType = TERM_MOOR_LARGE;
    else if (_stricmp(kind, "RING") == 0)
        m_Op.TerminalType = TERM_RING;
    else if (_stricmp(kind, "JUMP_GATE") == 0)
        m_Op.TerminalType = TERM_JUMP;
}

// Retail: 0x06f25090
int CObjListLaunch::GetType()
{
    return OBJLIST_LAUNCH;
}

// Retail: 0x06f27a10
void CObjListLaunch::SetLaunch(unsigned int const* launchObjectID, int dockIndex, int terminalType)
{
    m_Op.LaunchObjectID = *launchObjectID;
    m_Op.DockPortIndex = dockIndex;
    m_Op.TerminalType = terminalType;
}

// ---------------------------------------------------------------------------------------
// 0x16 WaitForPlayerManeuver, 0x19 TractorBeam
// ---------------------------------------------------------------------------------------

// Retail: 0x06f25140
CObjListWaitForPlayerManeuver::CObjListWaitForPlayerManeuver()
{
    m_BehaviorName[0] = '\0';
}

// Calls IsNpcShip() and drops the result, as in the original. No player: the directive stays
// current. A player in BEHAVIOR_FORMATION in the ship's formation finishes it; the player
// state is not null-checked.
// Retail: 0x06f27b80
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

// The original copies with an unbounded strcpy into the 0x20-byte m_BehaviorName, past the
// end of the object for 32 or more characters; here the copy stops at 31.
// Retail: 0x06f27c80
void CObjListWaitForPlayerManeuver::Parse(INIReader* reader)
{
    strncpy(m_BehaviorName, reader->GetValueString(0), sizeof(m_BehaviorName) - 1);
    m_BehaviorName[sizeof(m_BehaviorName) - 1] = '\0';
    m_Op.BehaviorName = m_BehaviorName;
}

// Retail: 0x06f251a0
int CObjListWaitForPlayerManeuver::GetType()
{
    return OBJLIST_WAIT_FOR_PLAYER_MANEUVER;
}

// No priority default here.
// Retail: 0x06f28dd0
bool CObjListTractorBeam::Execute(CContentShipBase* ship)
{
    return ship->SubmitDirective(&m_Op);
}

// Retail: 0x06eea870
int CObjListTractorBeam::GetType()
{
    return OBJLIST_TRACTOR_BEAM;
}

// Retail: 0x06f28df0
void CObjListTractorBeam::SetTarget(unsigned int targetID, bool field10)
{
    m_Op.TargetID = targetID;
    m_Op.Field10 = field10 ? 1 : 0;
}
