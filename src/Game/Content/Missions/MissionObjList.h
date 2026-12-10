// The [m_ObjList] directives: the commands a mission ini or a guide gives an NPC ship (goto,
// dock, formation, ...), one class per directive type.
//
// LoadObjList reads an [m_ObjList] section into a list of directives; CreateObjListDirective
// builds one directive per type; CContentShipBase runs them one after the other through
// Execute. The guides build them through the factory and the setters below. Every class
// derives from CObjListDirective (ObjListDirective.h) and embeds one pub::AI op. Each class is
// named after the [m_ObjList] key that creates it.
//
// Retail: Content.dll.

#pragma once

// The original factory does not write every member (the goto directives' m_FailTextID,
// CObjListSetPriority::m_Priority). Parse writes them before any reader runs; here they start
// at 0 so no member is indeterminate.

#include "ObjListDirective.h"
#include "Common/PubAI.h"
#include "Common/FixedString.h"

#include <list>
#include <vector>

class INIReader;
class CContentShipBase;
struct Formation;            // Formations.h

// The directive types of CreateObjListDirective, named after the [m_ObjList] keys LoadObjList
// maps to them. OBJLIST_TRACTOR_BEAM has no key (only the patrol guide creates it); the two
// values below it make nothing.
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

// *out = a new directive of the given type (OBJLIST_AVOIDANCE .. OBJLIST_WAIT_FOR_PLAYER_MANEUVER
// and OBJLIST_TRACTOR_BEAM; any other type gives null); returns *out != null.
bool __cdecl CreateObjListDirective(int type, CObjListDirective** out);

// Reads one [m_ObjList] section. *outNickname is CreateID("") first, then the "nickname" key;
// every directive key appends a new directive (its name is the whole line, then its Parse) to
// list, which holds one reference on it.
void __cdecl LoadObjList(INIReader* reader, std::list<CObjListDirective*>* list,
                         unsigned int* outNickname);

// "Avoidance": turns collision avoidance on or off for the ship and its formation mates.
class CObjListAvoidance : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;
    void SetAvoidance(bool avoid);

private:
    pub::AI::CSetFlagParams m_Op;
};

// "Delay": the ship waits a number of seconds.
class CObjListDelay : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;
    // m_DelaySeconds.
    void SetDelay(float seconds);

    pub::AI::CDirectiveDelayOp Op;
};

// "Idle": the ship idles. Parse is the base's.
class CObjListIdle : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    int GetType() override;

private:
    pub::AI::CDirectiveIdleOp m_Op;
};

// "GotoShip": the ship flies to an object.
class CObjListGotoShip : public CObjListDirective
{
public:
    CObjListGotoShip();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;
    // Goes to the object *targetID without flying through it.
    void SetTarget(unsigned int const* targetID, float range, float maxSpeed);

    int GetFailTextID() const { return m_FailTextID; }

private:
    struct LayoutCheck;

public:
    pub::AI::CDirectiveGotoOp Op;                     // +0x10c
private:
    // The text the mission fails with when the player does not follow this ship
    // (GUIDE_NOT_FOLLOWED, CContentNpcShip::OnCommLineDone); 1 is the default text 0x5462.
    // The same member in GotoSpline, GotoVec, Follow, Guide and GuideShip.
    int m_FailTextID = 0;                             // +0x17c Parse: 1, value 9
    FixedString<0x30> m_TargetName;                        // +0x180 -> Op.TargetID
    FixedString<0x30> m_ObjectName;                        // +0x1b4 -> Op.TetherObjectID
};

// "GotoSpline": the ship flies along a spline of four points.
class CObjListGotoSpline : public CObjListDirective
{
public:
    CObjListGotoSpline();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;

    int GetFailTextID() const { return m_FailTextID; }

private:
    struct LayoutCheck;

    pub::AI::CDirectiveGotoOp m_Op;                    // +0x10c
    int m_FailTextID = 0;                             // +0x17c Parse: 1, value 20
    FixedString<0x30> m_ObjectName;                        // +0x180 -> m_Op.TetherObjectID
};

// "GotoVec": the ship flies to a point.
class CObjListGotoVec : public CObjListDirective
{
public:
    CObjListGotoVec();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;
    // Goes to *destination without flying through it; objectID becomes the tether object
    // only when it holds an id value.
    void SetDestination(Vector const* destination, float range, float maxSpeed,
                        unsigned int objectID, bool noCruise, bool cruise);

    pub::AI::CDirectiveGotoOp Op;                     // +0x10c
    int FailTextID = 0;                             // +0x17c Parse: 1, value 11
    FixedString<0x30> ObjectName;                        // +0x180 -> Op.TetherObjectID
};

// "Trail": the ship trails a target at a distance.
class CObjListTrail : public CObjListDirective
{
public:
    CObjListTrail();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;
    void SetTarget(unsigned int const* targetID, float distance);

    void SetOpPriority(uint32_t priority) { m_Op.Priority = priority; }

private:
    pub::AI::CDirectiveTrailOp m_Op;
    FixedString<0x30> m_TargetName;                        // -> m_Op.TargetID
};

// "Follow": the ship follows a target at an offset.
class CObjListFollow : public CObjListDirective
{
public:
    CObjListFollow();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;

    int GetFailTextID() const { return m_FailTextID; }

private:
    struct LayoutCheck;

    int m_FailTextID = 0;                             // +0x10c Parse: 1 (no value)
    FixedString<0x30> m_TargetName;                        // +0x110 -> m_Op.TargetID
    pub::AI::CDirectiveFollowOp m_Op;                   // +0x144
};

// "Guide": the ship leads a target to a point while the target follows it.
class CObjListGuide : public CObjListDirective
{
public:
    CObjListGuide();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;
    void SetGuide(unsigned int const* targetID, Vector const* followOffset,
                  Vector const* destination, float range, bool noCruise, bool cruise,
                  bool startFollowing, bool flyThrough);

    void SetOpPriority(uint32_t priority) { m_Op.Priority = priority; }
    int GetFailTextID() const { return m_FailTextID; }

private:
    struct LayoutCheck;

    pub::AI::CDirectiveGuideOp m_Op;                    // +0x10c
    int m_FailTextID = 0;                             // +0x1c8 Parse: 1, value 19
    FixedString<0x30> m_TargetName;                        // +0x1cc -> m_Op.GotoParams.TetherObjectID
};

// "GuideShip": the ship leads a target to an object while the target follows it.
class CObjListGuideShip : public CObjListDirective
{
public:
    CObjListGuideShip();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;

    int GetFailTextID() const { return m_FailTextID; }

private:
    struct LayoutCheck;

    pub::AI::CDirectiveGuideOp m_Op;                    // +0x10c
    int m_FailTextID = 0;                             // +0x1c8 Parse: 1, value 17
    FixedString<0x30> m_ObjectName;                        // +0x1cc -> m_Op.GotoParams.TargetID
    FixedString<0x30> m_TargetName;                        // +0x200 -> m_Op.GotoParams.TetherObjectID
};

// "Face": the ship turns to face an object or a point.
class CObjListFace : public CObjListDirective
{
public:
    CObjListFace();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;

private:
    pub::AI::CDirectiveFaceOp m_Op;
    FixedString<0x30> m_TargetName;                        // -> m_Op.TargetID
};

// "SetLifeTime": sets the lifetime of the ship and its formation mates.
class CObjListSetLifeTime : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;

private:
    int m_LifeTime = 0;
};

// "SetPriority": sets the ship's directive priority.
class CObjListSetPriority : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;

private:
    int m_Priority = 0;                                // NORMAL 1, ALWAYS_EXECUTE 0
};

// "StayInRange" and "StayOutOfRange": keep the ship and its formation mates inside or outside
// a box, a sphere, or a sphere around a named object. The two classes differ only in the
// value Parse gives m_Op.ZoneInvertMode first (INVERT_NORMAL / INVERT_INVERTED).
class CObjListStayInRange : public CObjListDirective
{
public:
    CObjListStayInRange();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;
    // A sphere of the given radius around *center, not inverted.
    void SetSphere(Vector const* center, float radius);

private:
    pub::AI::CSetZoneBehaviorParams m_Op;
    FixedString<0x30> m_ObjectName;                        // -> m_Op.TargetID
};

class CObjListStayOutOfRange : public CObjListDirective
{
public:
    CObjListStayOutOfRange();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;

private:
    pub::AI::CSetZoneBehaviorParams m_Op;
    FixedString<0x30> m_ObjectName;                        // -> m_Op.TargetID
};

// "MakeNewFormation": forms a formation of the ship and the named ships.
class CObjListMakeNewFormation : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;

private:
    Formation* m_Formation = nullptr;
    std::vector<FixedString<0x30>> m_MemberNames;
    bool m_AddFollowers = false;                      // "ADD_FOLLOWERS"
};

// "FollowPlayer": the named ships follow the ship at the offsets of their formation slots.
class CObjListFollowPlayer : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;

private:
    Formation* m_Formation = nullptr;
    std::vector<FixedString<0x30>> m_MemberNames;
};

// "BreakFormation": the ship leaves its formation. Parse is the base's.
class CObjListBreakFormation : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    int GetType() override;
};

// "CancelObjective": cancels the ship's directives, or takes it out of its formation. Parse
// is the base's.
class CObjListCancelObjective : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    int GetType() override;
};

// "Dock": the ship docks with an object.
class CObjListDock : public CObjListDirective
{
public:
    CObjListDock();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;
    void SetTarget(unsigned int const* dockObjectID, unsigned int const* nextRingID);

    pub::AI::CDirectiveDockOp Op;
private:
    FixedString<0x30> m_ObjectName;                        // -> Op.TetherObjectID
};

// "InstantTradelane": puts the ship into a trade lane at once.
class CObjListInstantTradelane : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    // OBJLIST_DOCK (same body as CObjListDock::GetType).
    int GetType() override;
    void SetLane(unsigned int const* tradeLaneID, float offset,
                 unsigned int const* nextRingID);


    pub::AI::CDirectiveInstantTradelaneOp Op;
};

// "Launch": the ship launches from a dock object.
class CObjListLaunch : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;
    void SetLaunch(unsigned int const* launchObjectID, int dockIndex, int terminalType);

    void SetOpPriority(uint32_t priority) { m_Op.Priority = priority; }

private:
    pub::AI::CDirectiveLaunchOp m_Op;
};

// "WaitForPlayerManeuver": the ship waits until the player flies in its formation.
class CObjListWaitForPlayerManeuver : public CObjListDirective
{
public:
    CObjListWaitForPlayerManeuver();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    int GetType() override;

private:
    // BehaviorName points at m_BehaviorName.
    pub::AI::CDirectiveWaitForPlayerManeuverOp m_Op;
    char m_BehaviorName[0x20];
};

// A tractor beam on one target. No [m_ObjList] key creates it; Parse is the base's.
class CObjListTractorBeam : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    int GetType() override;
    void SetTarget(unsigned int targetID, bool field10);

    void SetOpPriority(uint32_t priority) { m_Op.Priority = priority; }

private:
    pub::AI::CDirectiveTractorBeamOp m_Op;
};

// The NPC ship's failure-text lookup picks the member only by the directive's GetType() code
// (OBJLIST_GOTO_SHIP / _SPLINE / _VEC at 0x17c, OBJLIST_FOLLOW at 0x10c, OBJLIST_GUIDE /
// _GUIDE_SHIP at 0x1c8). CObjListGuide and CObjListGuideShip also report OBJLIST_GOTO_VEC, so
// the raw 0x17c read also lands on their m_Op.GotoParams.TetherFarRange. These asserts pin
// the offsets that lookup depends on.
struct CObjListGotoShip::LayoutCheck
{
    static_assert(offsetof(CObjListGotoShip, m_FailTextID) == 0x17c, "GotoShip +0x17c");
};
struct CObjListGotoSpline::LayoutCheck
{
    static_assert(offsetof(CObjListGotoSpline, m_FailTextID) == 0x17c, "GotoSpline +0x17c");
};
static_assert(offsetof(CObjListGotoVec, FailTextID) == 0x17c, "GotoVec +0x17c");
struct CObjListFollow::LayoutCheck
{
    static_assert(offsetof(CObjListFollow, m_FailTextID) == 0x10c, "Follow +0x10c");
};
struct CObjListGuide::LayoutCheck
{
    static_assert(offsetof(CObjListGuide, m_Op) + offsetof(pub::AI::CDirectiveGuideOp, GotoParams) +
                      offsetof(pub::AI::CDirectiveGotoOp, TetherFarRange) == 0x17c,
                  "Guide +0x17c is GotoParams.TetherFarRange");
    static_assert(offsetof(CObjListGuide, m_FailTextID) == 0x1c8, "Guide +0x1c8");
};
struct CObjListGuideShip::LayoutCheck
{
    static_assert(offsetof(CObjListGuideShip, m_Op) + offsetof(pub::AI::CDirectiveGuideOp, GotoParams) +
                      offsetof(pub::AI::CDirectiveGotoOp, TetherFarRange) == 0x17c,
                  "GuideShip +0x17c is GotoParams.TetherFarRange");
    static_assert(offsetof(CObjListGuideShip, m_FailTextID) == 0x1c8, "GuideShip +0x1c8");
};
