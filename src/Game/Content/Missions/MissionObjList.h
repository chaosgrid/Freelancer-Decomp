// The [m_ObjList] directives: the commands a mission ini or a guide gives an NPC ship (goto,
// dock, formation, ...), one class per directive type.
//
// The loader FUN_06f25260 reads an [m_ObjList] section into a list of directives; the factory
// FUN_06f24870 builds one directive per type; the TU50 ship (ContentShipBase.h) runs them one
// after the other through slot 3 (Execute). The TU37 guides build them through the factory
// and the setters below. Every class derives from the abstract base of ObjListDirective.h
// (vtable 06fb8314) and embeds one pub::AI op at +0x10c; slots 0-2 (AddRef / Release / sdd
// 06f06eb0) and slot 6 (Save 06f25f30) are the base's in every vtable unless stated. No RTTI
// in Content: the class names are the [m_ObjList] keys that create them.
//
// Retail: Content.dll, TU40 (06f24670-06f28f60).

#pragma once

// Uninitialised retail members: the factory does not write every member (e.g. the goto int
// +0x17c, SetPriority's +0x10c). Parse writes them before any reader runs; the port starts
// them at 0 so no member is indeterminate.

#include "ObjListDirective.h"
#include "Common/PubAI.h"       // pub::AI ops
#include "Common/FixedString.h"   // TString

#include <list>
#include <vector>

class INIReader;
class CContentShipBase;
struct Formation;            // Formations.h (TU31)

// The directive types of CreateObjListDirective, named after the [m_ObjList] keys LoadObjList
// (FUN_06f25260) maps to them. 0x19 has no key (only PatrolGuides creates it); 0x17 / 0x18
// make nothing.
enum ObjListDirectiveType
{
    OBJLIST_AVOIDANCE = 0x0,                  // "Avoidance"
    OBJLIST_DELAY = 0x1,                      // "Delay"
    OBJLIST_IDLE = 0x2,                       // "Idle"
    OBJLIST_GOTO_SHIP = 0x3,                  // "GotoShip"
    OBJLIST_GOTO_SPLINE = 0x4,                // "GotoSpline"
    OBJLIST_GOTO_VEC = 0x5,                   // "GotoVec"
    OBJLIST_TRAIL = 0x6,                      // "Trail"
    OBJLIST_FOLLOW = 0x7,                     // "Follow"
    OBJLIST_GUIDE = 0x8,                      // "Guide"
    OBJLIST_GUIDE_SHIP = 0x9,                 // "GuideShip"
    OBJLIST_FACE = 0xa,                       // "Face"
    OBJLIST_SET_LIFE_TIME = 0xb,              // "SetLifeTime"
    OBJLIST_SET_PRIORITY = 0xc,               // "SetPriority"
    OBJLIST_STAY_IN_RANGE = 0xd,              // "StayInRange"
    OBJLIST_STAY_OUT_OF_RANGE = 0xe,          // "StayOutOfRange"
    OBJLIST_MAKE_NEW_FORMATION = 0xf,         // "MakeNewFormation"
    OBJLIST_FOLLOW_PLAYER = 0x10,             // "FollowPlayer"
    OBJLIST_BREAK_FORMATION = 0x11,           // "BreakFormation"
    OBJLIST_CANCEL_OBJECTIVE = 0x12,          // "CancelObjective"
    OBJLIST_DOCK = 0x13,                      // "Dock"
    OBJLIST_INSTANT_TRADELANE = 0x14,         // "InstantTradelane"
    OBJLIST_LAUNCH = 0x15,                    // "Launch"
    OBJLIST_WAIT_FOR_PLAYER_MANEUVER = 0x16,  // "WaitForPlayerManeuver"
    OBJLIST_TRACTOR_BEAM = 0x19,              // CObjListTractorBeam
};

// FUN_06f24870 (cdecl): *Out = a new directive of Type (0..0x16, 0x19; 0x17 / 0x18 and
// anything above 0x19 give null); returns *Out != null.
bool __cdecl CreateObjListDirective(int type, CObjListDirective** out);

// FUN_06f25260 (cdecl; callers in TU38): one [m_ObjList] section. *OutNickname
// = CreateID("") first, then the "nickname" key; every directive key appends a new directive
// (its Name = the whole line, then its Parse) to List, which holds one reference on it.
void __cdecl LoadObjList(INIReader* reader, std::list<CObjListDirective*>* list,
                         unsigned int* outNickname);

// Factory case 0, "Avoidance" (0x120, vtable 06fb9060).
class CObjListAvoidance : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f25f60
    void Parse(INIReader* reader) override;         // 06f25fe0
    int GetType() override;                          // 06ea1450: 0
    // FUN_06f26020 (caller TU21): m_FlagID = 0, m_Value = bAvoid.
    void SetAvoidance(bool avoid);

private:
    pub::AI::CSetFlagParams m_Op;                       // +0x10c
};

// Factory case 1, "Delay" (0x11c, vtable 06fb82f8).
class CObjListDelay : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f27900
    void Parse(INIReader* reader) override;         // 06f27950
    int GetType() override;                          // 06ee9e10: 1
    // FUN_06f27940: m_DelaySeconds.
    void SetDelay(float seconds);

    pub::AI::CDirectiveDelayOp m_Op;                    // +0x10c
};

// Factory case 2, "Idle" (0x118, vtable 06fb900c; Parse is the base's).
class CObjListIdle : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f27900 (ICF with Delay)
    int GetType() override;                          // 06ee9660: 2

private:
    pub::AI::CDirectiveIdleOp m_Op;                     // +0x10c
};

// Factory case 3, "GotoShip" (0x1e8, vtable 06fb8f64).
class CObjListGotoShip : public CObjListDirective
{
public:
    CObjListGotoShip();
    bool Execute(CContentShipBase* ship) override;   // 06f26040
    void Parse(INIReader* reader) override;         // 06f26190
    int GetType() override;                          // 06f5e540: 3
    // FUN_06f26150 (callers TU31, TU37): m_GotoKind = 0 (target
    // object), TargetId = *TargetId, bFlyThrough = 0, m_ArrivalRange = Range, MaxSpeed = Param3.
    void SetTarget(unsigned int const* targetID, float range, float param3);

    pub::AI::CDirectiveGotoOp& GetMutableOp() { return m_Op; }
    void SetOpPriority(uint32_t priority) { m_Op.m_Priority = priority; }
    int GetFailTextID() const { return m_FailTextID; }

private:
    struct LayoutCheck;

    pub::AI::CDirectiveGotoOp m_Op;                     // +0x10c
    // The text the mission fails with when the player does not follow this ship
    // (GUIDE_NOT_FOLLOWED, CContentNpcShip::OnCommLineDone); 1 is the default text 0x5462.
    // The same member in GotoSpline, GotoVec, Follow, Guide and GuideShip.
    int m_FailTextID = 0;                             // +0x17c Parse: 1, value 9
    FixedString<0x30> m_TargetName;                        // +0x180 -> Op.TargetId
    FixedString<0x30> m_ObjectName;                        // +0x1b4 -> Op.m_TetherObjectID
};

// Factory case 4, "GotoSpline" (0x1b4, vtable 06fb8f48).
class CObjListGotoSpline : public CObjListDirective
{
public:
    CObjListGotoSpline();
    bool Execute(CContentShipBase* ship) override;   // 06f263a0 (shared with GotoVec)
    void Parse(INIReader* reader) override;         // 06f26e60
    int GetType() override;                          // 06f25080: 4

    int GetFailTextID() const { return m_FailTextID; }

private:
    struct LayoutCheck;

    pub::AI::CDirectiveGotoOp m_Op;                    // +0x10c
    int m_FailTextID = 0;                             // +0x17c Parse: 1, value 20
    FixedString<0x30> m_ObjectName;                        // +0x180 -> Op.m_TetherObjectID
};

// Factory case 5, "GotoVec" (0x1b4, vtable 06fb8f2c).
class CObjListGotoVec : public CObjListDirective
{
public:
    CObjListGotoVec();
    bool Execute(CContentShipBase* ship) override;   // 06f263a0
    void Parse(INIReader* reader) override;         // 06f264d0
    int GetType() override;                          // 06ee99a0: 5
    // FUN_06f26460 (callers TU37, TU43, ...): m_GotoKind = 1 (a point), Destination,
    // m_ArrivalRange / MaxSpeed, m_TetherObjectID =
    // ObjectId when (ObjectId & 0x3fffffff) != 0, bFlyThrough = 0, m_GotoCruise = bCruise, m_GotoNoCruise
    // = bNoCruise.
    void SetDestination(Vector const* destination, float range, float maxSpeed,
                        unsigned int objectID, bool noCruise, bool cruise);

    pub::AI::CDirectiveGotoOp m_Op;                     // +0x10c
    int m_FailTextID = 0;                             // +0x17c Parse: 1, value 11
    FixedString<0x30> m_ObjectName;                        // +0x180 -> Op.m_TetherObjectID
};

// Factory case 6, "Trail" (0x15c, vtable 06fb8e30).
class CObjListTrail : public CObjListDirective
{
public:
    CObjListTrail();
    bool Execute(CContentShipBase* ship) override;   // 06f27520
    void Parse(INIReader* reader) override;         // 06f275d0
    int GetType() override;                          // 06f250c0: 6
    // FUN_06f275b0 (caller TU37).
    void SetTarget(unsigned int const* targetID, float distance);

    void SetOpPriority(uint32_t priority) { m_Op.m_Priority = priority; }

private:
    pub::AI::CDirectiveTrailOp m_Op;                    // +0x10c
    FixedString<0x30> m_TargetName;                        // +0x128 -> Op.TargetId
};

// Factory case 7, "Follow" (0x168, vtable 06fb8fb8).
class CObjListFollow : public CObjListDirective
{
public:
    CObjListFollow();
    bool Execute(CContentShipBase* ship) override;   // 06f27340
    void Parse(INIReader* reader) override;         // 06f27400
    int GetType() override;                          // 06f250d0: 7

    int GetFailTextID() const { return m_FailTextID; }

private:
    struct LayoutCheck;

    int m_FailTextID = 0;                             // +0x10c Parse: 1 (no value)
    FixedString<0x30> m_TargetName;                        // +0x110 -> Op.TargetId
    pub::AI::CDirectiveFollowOp m_Op;                   // +0x144
};

// Factory case 8, "Guide" (0x200, vtable 06fb8f9c).
class CObjListGuide : public CObjListDirective
{
public:
    CObjListGuide();
    bool Execute(CContentShipBase* ship) override;   // 06f266a0
    void Parse(INIReader* reader) override;         // 06f26810
    int GetType() override;                          // 06ee99a0: 5
    // FUN_06f26770 (callers TU37).
    void SetGuide(unsigned int const* targetID, Vector const* followOffset,
                  Vector const* destination, float range, bool noCruise, bool cruise,
                  bool startFollowing, bool flyThrough);

    void SetOpPriority(uint32_t priority) { m_Op.m_Priority = priority; }
    int GetFailTextID() const { return m_FailTextID; }

private:
    struct LayoutCheck;

    pub::AI::CDirectiveGuideOp m_Op;                    // +0x10c
    int m_FailTextID = 0;                             // +0x1c8 Parse: 1, value 19
    FixedString<0x30> m_TargetName;                        // +0x1cc -> m_GotoParams.m_TetherObjectID
};

// Factory case 9, "GuideShip" (0x234, vtable 06fb8f80).
class CObjListGuideShip : public CObjListDirective
{
public:
    CObjListGuideShip();
    bool Execute(CContentShipBase* ship) override;   // 06f26a90
    void Parse(INIReader* reader) override;         // 06f26bb0
    int GetType() override;                          // 06ee99a0: 5

    int GetFailTextID() const { return m_FailTextID; }

private:
    struct LayoutCheck;

    pub::AI::CDirectiveGuideOp m_Op;                    // +0x10c
    int m_FailTextID = 0;                             // +0x1c8 Parse: 1, value 17
    FixedString<0x30> m_ObjectName;                        // +0x1cc -> m_GotoParams.TargetId
    FixedString<0x30> m_TargetName;                        // +0x200 -> m_GotoParams.m_TetherObjectID
};

// Factory case 0xa, "Face" (0x188, vtable 06fb8f10).
class CObjListFace : public CObjListDirective
{
public:
    CObjListFace();
    bool Execute(CContentShipBase* ship) override;   // 06f27150
    void Parse(INIReader* reader) override;         // 06f271f0
    int GetType() override;                          // 06f25070: 0xa

private:
    pub::AI::CDirectiveFaceOp m_Op;                     // +0x10c
    FixedString<0x30> m_TargetName;                        // +0x154 -> Op.TargetId
};

// Factory case 0xb, "SetLifeTime" (0x110, vtable 06fb8e84).
class CObjListSetLifeTime : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f282e0
    void Parse(INIReader* reader) override;         // 06f28390
    int GetType() override;                          // 06f250e0: 0xb

private:
    int m_LifeTime = 0;                                // +0x10c
};

// Factory case 0xc, "SetPriority" (0x110, vtable 06fb8ea0).
class CObjListSetPriority : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f28260
    void Parse(INIReader* reader) override;         // 06f28280
    int GetType() override;                          // 06f250b0: 0xc

private:
    int m_Priority = 0;                                // +0x10c NORMAL 1, ALWAYS_EXECUTE 0
};

// Factory cases 0xd "StayInRange" (vtable 06fb8e68) and 0xe "StayOutOfRange" (06fb8e4c),
// both 0x180 with SetZoneBehaviorParams at +0x10c and a TString at +0x14c. Their Execute
// (06f27cb0 / 06f27fa0) and Parse (06f27df0 / 06f280a0) bodies differ only in the value
// Parse gives Op.m_InvertMode first (0 / 1).
class CObjListStayInRange : public CObjListDirective
{
public:
    CObjListStayInRange();
    bool Execute(CContentShipBase* ship) override;   // 06f27cb0
    void Parse(INIReader* reader) override;         // 06f27df0
    int GetType() override;                          // 06f250f0: 0xd
    // FUN_06f27db0 (callers TU61): Mode = m_InvertMode = 0,
    // TargetPoint = *Center, Radius = Radius.
    void SetSphere(Vector const* center, float radius);

private:
    pub::AI::CSetZoneBehaviorParams m_Op;               // +0x10c
    FixedString<0x30> m_ObjectName;                        // +0x14c -> Op.TargetId
};

class CObjListStayOutOfRange : public CObjListDirective
{
public:
    CObjListStayOutOfRange();
    bool Execute(CContentShipBase* ship) override;   // 06f27fa0
    void Parse(INIReader* reader) override;         // 06f280a0
    int GetType() override;                          // 06f25100: 0xe

private:
    pub::AI::CSetZoneBehaviorParams m_Op;               // +0x10c
    FixedString<0x30> m_ObjectName;                        // +0x14c -> Op.TargetId
};

// Factory case 0xf, "MakeNewFormation" (0x124, vtable 06fb8ed8, dtor 06f25210).
class CObjListMakeNewFormation : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f283b0
    void Parse(INIReader* reader) override;         // 06f28560
    int GetType() override;                          // 06f25110: 0xf

private:
    Formation* m_Formation = nullptr;                 // +0x10c
    std::vector<FixedString<0x30>> m_MemberNames;          // +0x110 (alloc byte, +0x114..+0x11c)
    bool m_AddFollowers = false;                      // +0x120 "ADD_FOLLOWERS"
};

// Factory case 0x10, "FollowPlayer" (0x120, vtable 06fb8ebc, dtor 06f25210).
class CObjListFollowPlayer : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f28840
    void Parse(INIReader* reader) override;         // 06f28ae0
    int GetType() override;                          // 06f25110: 0xf

private:
    Formation* m_Formation = nullptr;                 // +0x10c
    std::vector<FixedString<0x30>> m_MemberNames;          // +0x110
};

// Factory case 0x11, "BreakFormation" (0x10c, vtable 06fb9044; Parse is the base's).
class CObjListBreakFormation : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f28d70
    int GetType() override;                          // 06f25120: 0x11
};

// Factory case 0x12, "CancelObjective" (0x10c, vtable 06fb9028; Parse is the base's).
class CObjListCancelObjective : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f28d90
    int GetType() override;                          // 06f25130: 0x12
};

// Factory case 0x13, "Dock" (0x16c, vtable 06fb8ff0).
class CObjListDock : public CObjListDirective
{
public:
    CObjListDock();
    bool Execute(CContentShipBase* ship) override;   // 06f27660
    void Parse(INIReader* reader) override;         // 06f27710
    int GetType() override;                          // 06f250a0: 0x13
    // FUN_06f276f0 (callers TU37, TU53).
    void SetTarget(unsigned int const* dockObjectID, unsigned int const* nextRingID);

    pub::AI::CDirectiveDockOp const& GetOp() const { return m_Op; }
    pub::AI::CDirectiveDockOp& GetMutableOp() { return m_Op; }
    void SetOpPriority(uint32_t priority) { m_Op.m_Priority = priority; }

private:
    pub::AI::CDirectiveDockOp m_Op;                     // +0x10c
    FixedString<0x30> m_ObjectName;                        // +0x138 -> Op.m_TetherObjectID
};

// Factory case 0x14, "InstantTradelane" (0x124, vtable 06fb8fd4).
class CObjListInstantTradelane : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f27830
    void Parse(INIReader* reader) override;         // 06f278a0
    int GetType() override;                          // 06f250a0: 0x13 (same body as Dock's)
    // FUN_06f27870 (caller TU53).
    void SetLane(unsigned int const* tradeLaneID, float offset,
                 unsigned int const* nextRingID);

    pub::AI::CDirectiveInstantTradelaneOp& GetMutableOp() { return m_Op; }

private:
    pub::AI::CDirectiveInstantTradelaneOp m_Op;         // +0x10c
};

// Factory case 0x15, "Launch" (0x124, vtable 06fb8ef4).
class CObjListLaunch : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f27970
    void Parse(INIReader* reader) override;         // 06f27a40
    int GetType() override;                          // 06f25090: 0x15
    // FUN_06f27a10 (caller TU53).
    void SetLaunch(unsigned int const* launchObjectID, int dockIndex, int terminalType);

    void SetOpPriority(uint32_t priority) { m_Op.m_Priority = priority; }

private:
    pub::AI::CDirectiveLaunchOp m_Op;                   // +0x10c
};

// Factory case 0x16, "WaitForPlayerManeuver" (0x13c, ctor FUN_06f25140, vtable 06fb907c).
class CObjListWaitForPlayerManeuver : public CObjListDirective
{
public:
    CObjListWaitForPlayerManeuver();
    bool Execute(CContentShipBase* ship) override;   // 06f27b80
    void Parse(INIReader* reader) override;         // 06f27c80
    int GetType() override;                          // 06f251a0: 0x16

private:
    pub::AI::CDirectiveWaitForPlayerManeuverOp m_Op;    // +0x10c (m_BehaviorName -> +0x11c)
    char m_BehaviorName[0x20];                         // +0x11c
};

// Factory case 0x19 (0x120, ctor FUN_06f251b0, vtable 06fb9098; no [m_ObjList] key, Parse is
// the base's).
class CObjListTractorBeam : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;   // 06f28dd0
    int GetType() override;                          // 06eea870: 0x19
    // FUN_06f28df0 (caller TU37).
    void SetTarget(unsigned int targetID, bool field10);

    void SetOpPriority(uint32_t priority) { m_Op.m_Priority = priority; }

private:
    pub::AI::CDirectiveTractorBeamOp m_Op;              // +0x10c
};

// Retail reads some directive members by raw offset, choosing the offset only by the
// directive's GetType() code (the NPC ship's failure text read FUN_06f34100: 3/4/5 -> +0x17c,
// 7 -> +0x10c, 8/9 -> +0x1c8). GetType 5 is shared by GotoVec, Guide and GuideShip (all
// three vtables' slot +0x14 are 06ee99a0), so the +0x17c read also lands on the Guide ops'
// m_GotoParams.m_TetherFarRange. These asserts pin the offsets that read depends on.
struct CObjListGotoShip::LayoutCheck
{
    static_assert(offsetof(CObjListGotoShip, m_FailTextID) == 0x17c, "GotoShip +0x17c");
};
struct CObjListGotoSpline::LayoutCheck
{
    static_assert(offsetof(CObjListGotoSpline, m_FailTextID) == 0x17c, "GotoSpline +0x17c");
};
static_assert(offsetof(CObjListGotoVec, m_FailTextID) == 0x17c, "GotoVec +0x17c");
struct CObjListFollow::LayoutCheck
{
    static_assert(offsetof(CObjListFollow, m_FailTextID) == 0x10c, "Follow +0x10c");
};
struct CObjListGuide::LayoutCheck
{
    static_assert(offsetof(CObjListGuide, m_Op) + offsetof(pub::AI::CDirectiveGuideOp, m_GotoParams) +
                      offsetof(pub::AI::CDirectiveGotoOp, m_TetherFarRange) == 0x17c,
                  "Guide +0x17c is GotoParams.TetherFarRange");
    static_assert(offsetof(CObjListGuide, m_FailTextID) == 0x1c8, "Guide +0x1c8");
};
struct CObjListGuideShip::LayoutCheck
{
    static_assert(offsetof(CObjListGuideShip, m_Op) + offsetof(pub::AI::CDirectiveGuideOp, m_GotoParams) +
                      offsetof(pub::AI::CDirectiveGotoOp, m_TetherFarRange) == 0x17c,
                  "GuideShip +0x17c is GotoParams.TetherFarRange");
    static_assert(offsetof(CObjListGuideShip, m_FailTextID) == 0x1c8, "GuideShip +0x1c8");
};
