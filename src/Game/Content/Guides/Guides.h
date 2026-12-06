// The NPC guides: the long-running behaviour of an NPC ship, the guide descriptions that
// create them, and the [MetaBehavior] objects.
//
// A guide (CContentNpcShip +0x178) issues [ObjList] directives (MissionObjList.h) to the ship
// and reacts to its events. CreateGuide builds one from a guide description: CGuideDesc (types
// 1-4, built by the encounter / mission / random mission code) or a [MetaBehavior] object
// (types 5 / 6, loaded by LoadMetaBehavior). No RTTI in Content: the behavior names of
// ParseGuideBehavior give the type numbers (1 nothing, 2 trade, 3 patrol_path, 4 wander,
// 5 goto_guide, 6 dock_guide).
//
// Retail: Content.dll, TU37 (06f05d00-06f0e000).

#pragma once

#include "Core/ContentRef.h" // CContentRefObject (the ref-counted base 06fb43f8), RefHandle
#include "Common/PubAI.h"       // pub::AI::ContentCallback flee enums, Vector
#include "Server/Controller.h" // pub::Controller::Message (HandleEvent)
#include "Common/FixedString.h"   // TString

#include <list>
#include <vector>

class CContentGuide;
class INIReader;
class CContentNpcShip;    // ContentNpcShip.h (TU43)
struct CContentBase;      // BaseDB.h (TU17)
struct NNPathLeg;        // MissionNNPath.h (TU38; built by the TU53 path builder, SpacePaths.h)
struct PatrolPath;       // PatrolPath.h (the zone path of SpawnPlan kind 7)

// The guide types (CGuideDescBase::Type, CContentGuide::Type), named after the behavior
// names of ParseGuideBehavior. CreateGuide builds 1..6; type 7 gets no guide.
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

// FUN_06f07a80 (cdecl): "behavior = name" -> the guide type. Case-sensitive exact
// compares: trade 2, patrol_path 3, nothing 1, wander 4, goto_guide 5, dock_guide 6,
// patrol_guide 7; the empty string 0; anything else 1. Caller TU29 06ef615e.
int __cdecl ParseGuideBehavior(char const* name);

// ---------------------------------------------------------------------------------------
// Guide descriptions
// ---------------------------------------------------------------------------------------

// The head shared by both kinds of guide description: the ref-counted base
// (CContentRefObject, vtable 06fb43f8; slots 0-2 of every description vtable are AddRef
// 06eacd40, Release 06eacd50, sdd 06f06eb0), then +0x08 Type and +0x0c Ship, written by
// FUN_06f061b0 / FUN_06f06200 and FUN_06f06530. CreateGuide reads only Type; the guide ctors
// read Ship and the derived members.
class CGuideDescBase : public CContentRefObject
{
public:
    int m_Type;                                    // +0x08 CreateGuide's switch (1..6)
    CContentNpcShip* m_Ship;                       // +0x0c the NPC ship ctor stores itself

    CGuideDescBase(int inType, CContentNpcShip* inShip)
        : m_Type(inType)
        , m_Ship(inShip)
    {
    }
};

// The member handle that holds one reference on a guide description: CContentNpcShipParams
// +0xfc (ContentNpcShip.h), destroyed in the member order of FUN_06ef4bb0. The users (encounter spawn
// 06ef47c7, mission spawn 06f167ad) do their own AddRef / Release around raw assignments.
using GuideDescHandle = RefHandle<CGuideDescBase>;
// The same holder for a guide (e.g. the mission ship's +0x68 guide).
using ContentGuideHandle = RefHandle<CContentGuide>;

// The placement plan of one encounter spawn (0x38 bytes), CGuideDesc's +0x10 block: TU29
// FUN_06ef54e0 builds it on its stack (06ef57c7-06ef5832, the defaults below), TU53
// FUN_06f65f10 (PlaceSpawnFormation) fills it, TU29 FUN_06ef4eb0 copies it into the leader's
// guide description and TU53 FUN_06f63cc0 (the leader's trade targets) reads it.
// SpawnPlan::Kind: the encounter's arrival method that placed the formation (the trade lane,
// cruise and buzz kinds equal their EArrivalMethod index; every object arrival gives 2).
enum SpawnPlanKind
{
    SPAWN_PLAN_NONE = 0,         // not placed
    SPAWN_PLAN_TRADELANE = 1,    // FUN_06f65d20
    SPAWN_PLAN_DOCK = 2,         // FUN_06f65900; TU58 CreateNpcShips launches from DockTarget
    SPAWN_PLAN_CRUISE = 7,       // FUN_06f64800
    SPAWN_PLAN_BUZZ = 8,         // FUN_06f64fc0
};

struct SpawnPlan
{
    int kind = SPAWN_PLAN_NONE;         // +0x00 SpawnPlanKind
    unsigned int ringID = 0;            // +0x04 kind 1: the ring the ships leave the lane at
    unsigned int nextRingID = 0;        // +0x08 kind 1: the ring they were heading for
    unsigned int dockTarget = 0;        // +0x0c kind 2: the launching object
    Vector position;                    // +0x10 kind 7 / 8: the leader's position (unset before)
    Vector destination;                 // +0x1c kind 7 / 8: its first goto point (unset before)
    // +0x28: kind 7 along a zone path (FUN_06f64800, guide type 3): the path; +0x30 the point
    // index the ships head for, +0x34 the direction along the path (+1 / -1; FUN_06f61800).
    PatrolPath* path = nullptr;
    int pathPoint = -1;                 // +0x2c FUN_06f63cc0: the path point of the trade target
    int pathTargetPoint = -1;           // +0x30
    int pathDirection = 0;              // +0x34
};

// Guide description of the types 1-4 (0x64 bytes, vtable 06fb8224 = the three base slots).
// Built by the encounter / mission code (default ctor FUN_06f061b0, caller TU29 06ef4803;
// FUN_06f06200 (Type, Ship), callers RM 06f839c6 / 06f8a931) and handed to the NPC ship
// through its parameters (+0xfc); CreateGuide builds the guide from it.
struct CGuideDesc : public CGuideDescBase
{
    // +0x10..+0x47: the placement plan of the encounter spawn (TU29 FUN_06ef4eb0 copies the
    // spawner's plan here whole, 0xe dwords; TU53 FUN_06f63cc0 reads it). The ctors set
    // the same defaults as the spawner's local (+0x10..+0x1c 0, +0x38 0, +0x3c / +0x40 -1,
    // +0x44 0; +0x20..+0x37 unset).
    SpawnPlan m_Plan;
    // +0x48: the wander guide's zone (CreateGuide case 4 copies it to the guide's +0x2c; the
    // guide reads the zone id at +0 of it). Written by TU29 06ef4862.
    unsigned int const* m_WanderZone = nullptr;
    // +0x4c / +0x50: the goods the ship trades from the first target and back (TU44 cargo
    // generation 06f36b88-06f36b9c). The trade guide (FUN_06f06fe0) copies them to its
    // +0x2c / +0x30 and swaps them together with the two targets.
    unsigned int m_TradeGood = 0;
    unsigned int m_ReturnGood = 0;
    // +0x54 / +0x58: where the ship comes from and where it goes (the GCS "home" lines read
    // the origin, "going to" the destination), +0x5c / +0x60: the bases reached from them
    // (FUN_06f06260 through FUN_06f06300). The guides of types 1-4 copy them (+0x14..+0x20).
    unsigned int m_OriginID = 0;                  // +0x54
    unsigned int m_DestinationID = 0;                  // +0x58
    CContentBase* m_OriginBase = nullptr;         // +0x5c
    CContentBase* m_DestinationBase = nullptr;         // +0x60

    // FUN_06f061b0.
    CGuideDesc()
        : CGuideDescBase(0, nullptr)
    {
    }

    // FUN_06f06200 (RET 8): the default values with Type and Ship.
    CGuideDesc(int inType, CContentNpcShip* inShip)
        : CGuideDescBase(inType, inShip)
    {
    }

    // FUN_06f062d0 (RET 0x10): *OutId1 = +0x54, *OutId2 = +0x58; the bases only when their
    // out-pointer is given (the +0x60 one only after a given +0x5c one).
    void GetTargets(unsigned int* outID1, unsigned int* outID2, CContentBase** outBase1,
                    CContentBase** outBase2) const
    {
        *outID1 = m_OriginID;
        *outID2 = m_DestinationID;
        if (outBase1 == nullptr)
            return;
        *outBase1 = m_OriginBase;
        if (outBase2 == nullptr)
            return;
        *outBase2 = m_DestinationBase;
    }

    // FUN_06f06260 (RET 0x10; caller TU53 FUN_06f63cc0 06f647e5): the two
    // target ids and their bases (FindTargetBase; ClassIds goes to it by value).
    void SetTargets(unsigned int const* id1, unsigned int const* id2,
                    std::vector<unsigned int> const* classIDs, int const* rep);
    // FUN_06f06300 (RET 0x18): the base of target *ObjectId -- through a jump gate / hole
    // (type 0x40) a random base of the destination system accepting *Rep's affiliation
    // (TU53 IsBaseOfAffiliation), else the object's docking target; FindContentBaseInfo of
    // it. ClassIds is passed by value and not read.
    CContentBase* FindTargetBase(unsigned int const* objectID,
                                 std::vector<unsigned int> classIDs, int const* rep);
};

// [MetaBehavior] object (base vtable 06fb8230 = the three head slots + Parse; ctor part
// FUN_06f06530 (Type, Ship) with +0x10 Line empty). The [MetaBehavior] section loader
// LoadMetaBehavior builds one per MB_GOTOGUIDE / MB_DOCKGUIDE value; the mission hands it to
// CreateGuide as the description of a guide of type 5 / 6.
class CMetaBehavior : public CGuideDescBase
{
public:
    FixedString<0x100> m_Line;                         // +0x10 the whole value line

    CMetaBehavior(int inType, CContentNpcShip* inShip)
        : CGuideDescBase(inType, inShip)
    {
        m_Line.Clear();
    }

    // Slot 3 (+0x0c), base 06ebf6f0: nothing.
    virtual void Parse(INIReader* reader)
    {
        (void)reader;
    }
};

// MB_GOTOGUIDE (0x178, vtable 06fb82d8 {.., sdd 06f07c10, Parse 06f07c30}; ctor FUN_06f07b60,
// inlined in the loader; dtor FUN_06f06840). Values: name, x1 y1 z1, x2 y2 z2, int, [bool],
// [NORMAL | ALWAYS_EXECUTE].
class CMbGotoGuide : public CMetaBehavior
{
public:
    // FUN_06f07b60: head (Type 5, Ship 0), Priority 0, Legs empty, m_TargetName empty, the
    // three flags 0 / 0 / 1.
    CMbGotoGuide();
    // FUN_06f06840: frees Legs.
    ~CMbGotoGuide() override;

    // FUN_06f07c30 (RET 4).
    void Parse(INIReader* reader) override;

    // +0x114: the priority the goto guide gives its Guide directives (their Op.Priority):
    // "NORMAL" 1, "ALWAYS_EXECUTE" 0, else 0 from the ctor.
    int m_Priority = 0;
    std::list<NNPathLeg> m_Legs;                  // +0x118 copied into the guide's path
    // +0x124 / +0x130: the ctor does not write them (the dock description never sets +0x130;
    // the dock guide replaces the copied value with its target's position). The port starts
    // them at 0 instead of heap garbage.
    Vector m_FirstPosition = {};                   // +0x124 values 1-3; guide +0x118
    Vector m_Destination = {};                     // +0x130 values 4-6 (goto only)
    float m_Range = 0.0f;                          // +0x13c value 7 (int); dock guide: value 5
    FixedString<0x30> m_TargetName;                    // +0x140 value 0
    // Retail: only the ctor writes +0x174 / +0x175 (FUN_06f07b60, the loader's inlined copy
    // 06f066c5); no value of the line sets them, so the guide's cruise flags are always 0.
    unsigned char m_Cruise = 0;                   // +0x174 guide +0x16c
    unsigned char m_NoCruise = 0;                 // +0x175 guide +0x16d
    unsigned char m_StartFollowing = 1;               // +0x176 value 8 (bool); guide +0x16e
};

// MB_DOCKGUIDE (0x17c, vtable 06fb82b8 {.., sdd 06f07c10, Parse 06f0a030}; the loader runs
// FUN_06f07b60 and sets this vtable). Values: name, x y z, dock target nickname, float.
class CMbDockGuide : public CMbGotoGuide
{
public:
    CMbDockGuide() = default;

    // FUN_06f0a030 (RET 4).
    void Parse(INIReader* reader) override;

    unsigned int m_DockTargetID = 0;               // +0x178 value 4 (GetNicknameId)
};

// FUN_06f065e0 (cdecl; callers TU38 06f107ea, 06f18455): one [MetaBehavior] section. Per value:
// "nickname" -> *OutNickname = CreateID(value); "system" -> ignored; MB_GOTOGUIDE /
// MB_DOCKGUIDE (stricmp on the value name) -> a new object (Type 5 / 6, Line = the whole
// line, then Parse) appended to List, which holds its one reference. Other values are
// skipped. Unlike LoadObjList, *OutNickname is not reset first.
void __cdecl LoadMetaBehavior(INIReader* reader, std::list<CMetaBehavior*>* list,
                              unsigned int* outNickname);

// ---------------------------------------------------------------------------------------
// Guide base
// ---------------------------------------------------------------------------------------

// Guide base (retail vtable 06fb8240, 15 slots, 0x14 bytes; ctor FUN_06f06560). The NPC ship
// owns one at +0x178 (refcounted) and forwards its AI events to it.
class CContentGuide : public CContentRefObject
{
protected:
    CContentNpcShip* m_Ship;                       // +0x08 desc +0x0c; SetShip

private:
    int m_Type;                                    // +0x0c desc +0x08; GetType

protected:
    bool m_Done = false;                          // +0x10 IsDone

public:
    // FUN_06f06560 (RET 4): refcounted base (CContentRefObject, vtable 06fb43f8, count 1),
    // Ship / Type from the description, m_Done 0, vtable 06fb8240 (slots 0-2 = the base's
    // AddRef 06eacd40, Release 06eacd50, sdd 06f06eb0).
    explicit CContentGuide(CGuideDescBase const* desc)
        : m_Ship(desc->m_Ship)
        , m_Type(desc->m_Type)
    {
    }
    // The Clone slots start from a member-wise copy of the base (06f06f0a-06f06f25 and the
    // other Clone bodies copy the reference count too, so the copy starts with the source's
    // count).
    CContentGuide(CContentGuide const& other) = default;

    // Slot 2 (06f06eb0).
    ~CContentGuide() override = default;
    // +0x0c purecall. Name from the bodies: every override is operator new(own size) plus a
    // member-wise copy of this (06f06ed0, 06f07180, 06f0adb0, 06f0b350, 06f08140, 06f0a3b0).
    virtual CContentGuide* Clone() = 0;
    // +0x10 purecall. Name from the bodies: every override hands directives to the ship
    // (CancelDirectives + AddDirective + RestartDirectives 06f06fa0 / 06f0bb14, SetDirectives
    // 06f072db / 06f09f5f); the NPC ship calls it when it has no directives (06f33c74,
    // 06f34b59, 06f34be1).
    virtual void Start() = 0;
    // +0x14 purecall. Name from the bodies: they only zero the state (06f061a0 +0x24 = 0,
    // 06f0aa10 +0x28 = 0, 06f087e0 state 1 / previous 0); FUN_06f34b70's third argument.
    virtual void Reset() = 0;
    // +0x18 purecall. Name from the caller: the ship's DirectiveCallback forwards here when
    // its own directive list is empty (06f33fbe); 06f0af30 restarts (Start).
    virtual void OnDirectivesDone(int completedBehavior, int directiveResult) = 0;
    // +0x1c, 06ea1490 (RET 8). Name from the caller: SpaceSupport's message id and parms,
    // forwarded by FUN_06f34c30; the goto guide switches on message ids (06f08d0f).
    virtual void HandleEvent(pub::Controller::Message msgID, void const* parms)
    {
        (void)msgID;
        (void)parms;
    }
    // +0x20, 06ebf700.
    virtual void SetShip(CContentNpcShip* inShip)
    {
        m_Ship = inShip;
    }
    // +0x24, 06f06190.
    virtual bool IsDone()
    {
        return m_Done;
    }
    // +0x28, 06fa8130.
    virtual int GetType()
    {
        return m_Type;
    }
    // +0x2c, 06ebf6f0: the ship's scan_state_change.
    virtual void OnScanStateChange(bool scanning)
    {
        (void)scanning;
    }
    // +0x30, 06f06590: the ship's request_flee_destination.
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
    // +0x34, 06f065a0 (RET 0x10). Each out-base is tested on its own, unlike the overrides.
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
    // +0x38, 06ebf720. Name from the overrides: the goto / dock guides recompute
    // their target id from its name here (06f07ec0, 06f0a5d0: FindObjectIDByName).
    virtual void RefreshTarget()
    {
    }
};

// FUN_06f05f00 (cdecl; callers NPC ship 06f33c58 / 06f34b3b, mission 06f10acf): build the
// guide of Desc->Type (1..6) and store it in *InOutGuide; the previous guide is released
// (any other type leaves *InOutGuide null). Returns *InOutGuide != null.
bool __cdecl CreateGuide(CGuideDescBase* desc, CContentGuide** inOutGuide);
