// The NPC guides: the long-running behaviour of an NPC ship, the guide descriptions that
// create them, and the [MetaBehavior] objects.
//
// A guide (held by CContentNpcShip) issues [ObjList] directives (MissionObjList.h) to the ship
// and reacts to its events. CreateGuide builds one from a guide description: CGuideDesc (types
// 1-4, built by the encounter / mission / random mission code) or a [MetaBehavior] object
// (types 5 / 6, loaded by LoadMetaBehavior). The type numbers follow the behavior names of
// ParseGuideBehavior (GuideType).
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentRef.h"
#include "Common/PubAI.h"
#include "Server/Controller.h"
#include "Common/FixedString.h"

#include <list>
#include <vector>

class CContentGuide;
class INIReader;
class CContentNpcShip;    // ContentNpcShip.h
struct CContentBase;      // BaseDB.h
struct NNPathLeg;        // MissionNNPath.h (built by the path builder, SpacePaths.h)
struct PatrolPath;       // PatrolPath.h (the zone path of a SPAWN_PLAN_CRUISE plan)

// The guide types (CGuideDescBase::Type, CContentGuide::GetType), named after the behavior
// names of ParseGuideBehavior. CreateGuide builds GUIDE_TYPE_NOTHING..GUIDE_TYPE_DOCK;
// GUIDE_TYPE_PATROL_GUIDE gets no guide.
enum GuideType
{
    GUIDE_TYPE_NONE = 0,           // the empty name
    GUIDE_TYPE_NOTHING = 1,        // "nothing", and any unknown name
    GUIDE_TYPE_TRADE = 2,          // "trade"
    GUIDE_TYPE_PATROL_PATH = 3,    // "patrol_path"
    GUIDE_TYPE_WANDER = 4,         // "wander"
    GUIDE_TYPE_GOTO = 5,           // "goto_guide" (MB_GOTOGUIDE)
    GUIDE_TYPE_DOCK = 6,           // "dock_guide" (MB_DOCKGUIDE)
    GUIDE_TYPE_PATROL_GUIDE = 7,   // "patrol_guide"
};

// "behavior = name" -> the GuideType. Case-sensitive exact compares; the empty string gives
// GUIDE_TYPE_NONE, any other unknown name GUIDE_TYPE_NOTHING.
int __cdecl ParseGuideBehavior(char const* name);

// ---------------------------------------------------------------------------------------
// Guide descriptions
// ---------------------------------------------------------------------------------------

// The head shared by both kinds of guide description: the ref-counted base, then Type and
// Ship. CreateGuide reads only Type; the guide constructors read Ship and the derived members.
class CGuideDescBase : public CContentRefObject
{
public:
    int Type;                                    // GuideType, CreateGuide's switch
    CContentNpcShip* Ship;                       // the NPC ship's constructor stores itself

    CGuideDescBase(int inType, CContentNpcShip* inShip)
        : Type(inType)
        , Ship(inShip)
    {
    }
};

// The member handle that holds one reference on a guide description (CContentNpcShipParams,
// ContentNpcShip.h). The encounter and mission spawns do their own AddRef / Release around raw
// assignments.
using GuideDescHandle = RefHandle<CGuideDescBase>;
// The same holder for a guide (e.g. the mission ship's guide).
using ContentGuideHandle = RefHandle<CContentGuide>;

// The placement plan of one encounter spawn (CGuideDesc::Plan): the encounter spawner builds
// it with the defaults below, PlaceSpawnFormation fills it, the spawner copies it into the
// leader's guide description and the leader's trade target code reads it.
// SpawnPlan::Kind: the encounter's arrival method that placed the formation (the trade lane,
// cruise and buzz kinds equal their EArrivalMethod index; every object arrival gives
// SPAWN_PLAN_DOCK).
enum SpawnPlanKind
{
    SPAWN_PLAN_NONE = 0,         // not placed
    SPAWN_PLAN_TRADELANE = 1,
    SPAWN_PLAN_DOCK = 2,         // CreateNpcShips launches from DockTarget
    SPAWN_PLAN_CRUISE = 7,
    SPAWN_PLAN_BUZZ = 8,
};

struct SpawnPlan
{
    int Kind = SPAWN_PLAN_NONE;         // SpawnPlanKind
    unsigned int RingID = 0;            // SPAWN_PLAN_TRADELANE: the ring the ships leave the lane at
    unsigned int NextRingID = 0;        // SPAWN_PLAN_TRADELANE: the ring they were heading for
    unsigned int DockTarget = 0;        // SPAWN_PLAN_DOCK: the launching object
    Vector Position;                    // CRUISE / BUZZ: the leader's position (unset before)
    Vector Destination;                 // CRUISE / BUZZ: its first goto point (unset before)
    // SPAWN_PLAN_CRUISE along a zone path (GUIDE_TYPE_PATROL_PATH): the path; PathTargetPoint
    // the point index the ships head for, PathDirection the direction along the path (+1 / -1).
    PatrolPath* Path = nullptr;
    int PathPoint = -1;                 // the path point of the trade target
    int PathTargetPoint = -1;
    int PathDirection = 0;
};

// Guide description of the types nothing, trade, patrol_path and wander. Built by the
// encounter, mission and random mission code and handed to the NPC ship through its
// parameters; CreateGuide builds the guide from it.
struct CGuideDesc : public CGuideDescBase
{
    // The placement plan of the encounter spawn (the spawner copies its plan here whole). The
    // constructors set the same defaults as the spawner's local.
    SpawnPlan Plan;
    // The wander guide's zone (CWanderGuide copies the pointer; the guide reads the zone id
    // through it). Written by the encounter spawner.
    unsigned int const* WanderZone = nullptr;
    // The goods the ship trades from the first target and back (set by the cargo generation).
    // The trade guide copies them to m_TradeGood / m_ReturnGood and swaps them together with
    // the two targets.
    unsigned int TradeGood = 0;
    unsigned int ReturnGood = 0;
    // Where the ship comes from and where it goes (the GCS "home" lines read the origin,
    // "going to" the destination), and the bases reached from them (SetTargets through
    // FindTargetBase). CTargetGuide copies them.
    unsigned int OriginID = 0;
    unsigned int DestinationID = 0;
    CContentBase* OriginBase = nullptr;
    CContentBase* DestinationBase = nullptr;

    CGuideDesc()
        : CGuideDescBase(0, nullptr)
    {
    }

    // The default values with Type and Ship.
    CGuideDesc(int inType, CContentNpcShip* inShip)
        : CGuideDescBase(inType, inShip)
    {
    }

    // *outID1 = OriginID, *outID2 = DestinationID; the bases only when their out-pointer is
    // given (DestinationBase only after a given OriginBase one).
    void GetTargets(unsigned int* outID1, unsigned int* outID2, CContentBase** outBase1,
                    CContentBase** outBase2) const
    {
        *outID1 = OriginID;
        *outID2 = DestinationID;
        if (outBase1 == nullptr)
            return;
        *outBase1 = OriginBase;
        if (outBase2 == nullptr)
            return;
        *outBase2 = DestinationBase;
    }

    // The two target ids and their bases (FindTargetBase; classIDs goes to it by value).
    void SetTargets(unsigned int const* id1, unsigned int const* id2,
                    std::vector<unsigned int> const* classIDs, int const* rep);
    // The base of target *objectID: through a jump object (OBJ_JUMP_GATE) a random base of
    // the destination system accepting *rep's affiliation (IsBaseOfAffiliation), else the
    // object's docking target; FindContentBaseInfo of it. classIDs is passed by value and not
    // read.
    CContentBase* FindTargetBase(unsigned int const* objectID,
                                 std::vector<unsigned int> classIDs, int const* rep);
};

// [MetaBehavior] object. The [MetaBehavior] section loader LoadMetaBehavior builds one per
// MB_GOTOGUIDE / MB_DOCKGUIDE value; the mission hands it to CreateGuide as the description of
// a goto or dock guide.
class CMetaBehavior : public CGuideDescBase
{
public:
    FixedString<0x100> Line;                         // the whole value line

    CMetaBehavior(int inType, CContentNpcShip* inShip)
        : CGuideDescBase(inType, inShip)
    {
        Line.Clear();
    }

    // Nothing in the base.
    virtual void Parse(INIReader* reader)
    {
        (void)reader;
    }
};

// MB_GOTOGUIDE. Values: name, x1 y1 z1, x2 y2 z2, int, [bool], [NORMAL | ALWAYS_EXECUTE].
class CMbGotoGuide : public CMetaBehavior
{
public:
    // Head (GUIDE_TYPE_GOTO, no ship), Priority 0, Legs empty, TargetName empty, the three
    // flags 0 / 0 / 1.
    CMbGotoGuide();
    // Frees Legs.
    ~CMbGotoGuide() override;

    void Parse(INIReader* reader) override;

    // The priority the goto guide gives its Guide directives (their Op.Priority):
    // "NORMAL" 1, "ALWAYS_EXECUTE" 0, else 0 from the constructor.
    int Priority = 0;
    std::list<NNPathLeg> Legs;                  // copied into the guide's path
    // The original's constructor leaves FirstPosition and Destination unset (the dock
    // description never sets Destination; the dock guide replaces the copied value with its
    // target's position); here they start at 0.
    Vector FirstPosition = {};                   // values 1-3; guide m_FirstPosition
    Vector Destination = {};                     // values 4-6 (goto only)
    float Range = 0.0f;                          // value 7 (int); dock guide: value 5
    FixedString<0x30> TargetName;                    // value 0
    // Only the constructor writes Cruise and NoCruise; no value of the line sets them, so the
    // guide's cruise flags are always 0.
    unsigned char Cruise = 0;                   // guide m_Cruise
    unsigned char NoCruise = 0;                 // guide m_NoCruise
    unsigned char StartFollowing = 1;               // value 8 (bool); guide m_StartFollowing
};

// MB_DOCKGUIDE. Values: name, x y z, dock target nickname, float.
class CMbDockGuide : public CMbGotoGuide
{
public:
    CMbDockGuide() = default;

    void Parse(INIReader* reader) override;

    unsigned int DockTargetID = 0;               // value 4 (GetNicknameID)
};

// One [MetaBehavior] section. Per value: "nickname" -> *outNickname = CreateID(value);
// "system" -> ignored; MB_GOTOGUIDE / MB_DOCKGUIDE (stricmp on the value name) -> a new object
// (GUIDE_TYPE_GOTO / GUIDE_TYPE_DOCK, Line = the whole line, then Parse) appended to list,
// which holds its one reference. Other values are skipped. Unlike LoadObjList, *outNickname
// is not reset first.
void __cdecl LoadMetaBehavior(INIReader* reader, std::list<CMetaBehavior*>* list,
                              unsigned int* outNickname);

// ---------------------------------------------------------------------------------------
// Guide base
// ---------------------------------------------------------------------------------------

// Guide base. The NPC ship owns one (refcounted) and forwards its AI events to it.
class CContentGuide : public CContentRefObject
{
protected:
    CContentNpcShip* m_Ship;                       // desc Ship; SetShip

private:
    int m_Type;                                    // desc Type; GetType

protected:
    bool m_Done = false;                          // IsDone

public:
    // Refcounted base (count 1), m_Ship / m_Type from the description, m_Done false.
    explicit CContentGuide(CGuideDescBase const* desc)
        : m_Ship(desc->Ship)
        , m_Type(desc->Type)
    {
    }
    // The Clone overrides start from a member-wise copy of the base, reference count
    // included, so the copy starts with the source's count.
    CContentGuide(CContentGuide const& other) = default;

    ~CContentGuide() override = default;
    // A heap copy: every override is new of its own class plus a member-wise copy of this.
    virtual CContentGuide* Clone() = 0;
    // Hands directives to the ship (IssueOnlyDirective or SetDirectives); the NPC ship calls
    // it when it has no directives.
    virtual void Start() = 0;
    // Sets the guide's state back to its start; the overrides only reset their state members.
    virtual void Reset() = 0;
    // The ship's CDirectiveCallback forwards here when its own directive list is empty; most
    // overrides restart (Start).
    virtual void OnDirectivesDone(int completedBehavior, int directiveResult) = 0;
    // SpaceSupport's message id and parms, forwarded by the NPC ship; the goto guide switches
    // on the message id.
    virtual void HandleEvent(pub::Controller::Message msgID, void const* parms)
    {
        (void)msgID;
        (void)parms;
    }
    virtual void SetShip(CContentNpcShip* inShip)
    {
        m_Ship = inShip;
    }
    virtual bool IsDone()
    {
        return m_Done;
    }
    virtual int GetType()
    {
        return m_Type;
    }
    // The ship's ScanStateChange.
    virtual void OnScanStateChange(bool scanning)
    {
        (void)scanning;
    }
    // The ship's RequestFleeDestination.
    virtual bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                        Vector& outPosition, unsigned int& outParam,
                                        float& outFloat)
    {
        (void)outType;
        (void)outPosition;
        (void)outParam;
        (void)outFloat;
        return false;
    }
    // Each out-base is tested on its own, unlike the overrides.
    virtual void GetTargets(unsigned int* outID1, unsigned int* outID2, CContentBase** outBase1,
                            CContentBase** outBase2)
    {
        *outID2 = 0;
        *outID1 = 0;
        if (outBase1 != nullptr)
            *outBase1 = nullptr;
        if (outBase2 != nullptr)
            *outBase2 = nullptr;
    }
    // The goto and dock guides recompute their target id from its name here
    // (FindObjectIDByName).
    virtual void RefreshTarget()
    {
    }
};

// Builds the guide of desc->Type and stores it in *inOutGuide; the previous guide is released
// (a type without a guide leaves *inOutGuide null). Returns *inOutGuide != null.
bool __cdecl CreateGuide(CGuideDescBase* desc, CContentGuide** inOutGuide);
