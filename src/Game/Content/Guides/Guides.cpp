// The guide base, the guide descriptions, CreateGuide and the nothing, trade and wander guides
// with their routes.
//
// The goto and dock guides are in GotoGuides.cpp, the patrol guide in PatrolGuides.cpp; the
// classes are in GuidesInternal.h.
//
// Retail: Content.dll, TU37 (06f05d00-06f0e000).

#include "Guides.h"
#include "GuidesInternal.h"
#include "Bases/BaseDB.h"               // FindContentBaseInfo (CGuideDesc::FindTargetBase)
#include "NPCs/ContentShipBase.h"         // CContentShipBase directive list
#include "SpaceSupport/DockQueues.h"           // GetShipDockingTarget, CollectFormationMembers
#include "Missions/MissionObject.h"        // NNPathLeg, MissionDirectiveList
#include "Missions/MissionObjList.h"       // CreateObjListDirective and the directive setters
#include "NPCs/ContentNpcShip.h"              // CContentNpcShip
#include "SpaceSupport/SpacePaths.h"           // BuildNNPath, BuildPathDirectives, the wander helpers
#include "Universe/SystemInfo.h"
#include "Core/StaticIDs.h"     // TU37's 16 static-init thunks 06f05d00-06f05ee0
#include "Core/ContentInternal.h"      // SubtractVectors (FUN_06eeaee0)
#include "Core/RandomIndex.h"
#include "Common/FLIDMaker.h"            // CreateID
#include "Common/INIReader.h"
#include "Server/Pub.h"        // pub::GetNicknameId, pub::SpaceObj, pub::Zone

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

// TU37 globals written by its static initializer table (06fcda18..06fcda64).
// LAB_06f07450: DAT_06fd0648 = DAT_06fb8100 * DAT_06fb8100 (10000 squared).
float g_GuideLaneEntryRangeSquared = 10000.0f * 10000.0f;
// LAB_06f084b0: DAT_06fd0644 = CreateID("LARGE_SHIPS") (goto guide state 3).
unsigned int g_GuideLargeShipsClass = CreateID("LARGE_SHIPS");
// LAB_06f08910 / LAB_06f08920: DAT_06fd0640 = DAT_06fb80ec (-0.6f), DAT_06fd063c =
// DAT_06fb80f4 (0.6f). The attitude window of the patrol scanner's targets
// (CCargoScanRoute::FindScanTarget, 06f0c8e7 / 06f0c8ed; PatrolGuides.cpp).
float g_PatrolScanMinAttitude = -0.6f;
float g_PatrolScanMaxAttitude = 0.6f;
// DAT_06fce590 (.data, 150.0f, one reader: the wander guide 06f0b457, no writer).
float g_WanderObstacleRange = 150.0f;

// Helpers local to this file.
namespace
{
    // FUN_06f0bb80 (cdecl): *Out = A + B.
    Vector Add(Vector const& a, Vector const& b)
    {
        Vector out;
        out.x = a.x + b.x;
        out.y = a.y + b.y;
        out.z = a.z + b.z;
        return out;
    }
} // namespace

// The ship's position (FUN_06eb70f0), as the guide bodies fetch it.
Vector GetShipPosition(CContentNpcShip* ship)
{
    Vector position;
    ship->GetPosition(&position);                                       // FUN_06eb70f0
    return position;
}

// FUN_06f0de80.
void AssignDirective(CObjListDirective** slot, CObjListDirective* newObject)
{
    if (*slot == newObject)
        return;
    if (*slot != nullptr)
    {
        (*slot)->Release();
        *slot = nullptr;
    }
    *slot = newObject;
    if (newObject != nullptr)
        newObject->AddRef();
}

// FUN_06f57740 + FUN_06f577d0 + FUN_06f57c00 on the guide's ship.
void IssueOnlyDirective(CContentNpcShip* ship, CObjListDirective* directive)
{
    ship->CancelDirectives();
    ship->AddDirective(directive);
    ship->RestartDirectives();
}

// FUN_06f07a80. Any other non-empty name (compared against DAT_06fb572c "") gives 1.
int __cdecl ParseGuideBehavior(char const* name)
{
    if (strcmp(name, "trade") == 0)
        return GUIDE_TYPE_TRADE;
    if (strcmp(name, "patrol_path") == 0)
        return GUIDE_TYPE_PATROL_PATH;
    if (strcmp(name, "nothing") == 0)
        return GUIDE_TYPE_NOTHING;
    if (strcmp(name, "wander") == 0)
        return GUIDE_TYPE_WANDER;
    if (strcmp(name, "goto_guide") == 0)
        return GUIDE_TYPE_GOTO;
    if (strcmp(name, "dock_guide") == 0)
        return GUIDE_TYPE_DOCK;
    if (strcmp(name, "patrol_guide") == 0)
        return GUIDE_TYPE_PATROL_GUIDE;
    return name[0] != '\0' ? GUIDE_TYPE_NOTHING : GUIDE_TYPE_NONE;
}

// ---------------------------------------------------------------------------------------
// [MetaBehavior]
// ---------------------------------------------------------------------------------------

// FUN_06f07b60: head (FUN_06f06530 inline: RefCount 1, Type 5, Ship 0,
// Line empty), +0x114 = 0, the leg list (+0x118 allocator byte, +0x11c head, +0x120 size 0),
// +0x13c = 0, m_TargetName empty, +0x174 = 0, +0x175 = 0, +0x176 = 1, vtable 06fb82d8. The
// positions +0x124 / +0x130 are not written.
CMbGotoGuide::CMbGotoGuide()
    : CMetaBehavior(GUIDE_TYPE_GOTO, nullptr)
{
    m_TargetName.Clear();
}

// FUN_06f06840 (called by the sdd 06f07c10): every leg node erased
// (FUN_06ecfe80), the head freed, then the base vptr.
CMbGotoGuide::~CMbGotoGuide() = default;

// FUN_06f07c30. The float values are read 3, 2, 1 and 6, 5, 4 (the order
// does not matter: get_value_float has no side effect on the reader's position).
void CMbGotoGuide::Parse(INIReader* reader)
{
    m_TargetName = reader->GetValueString(0);
    m_FirstPosition.z = reader->GetValueFloat(3);
    m_FirstPosition.y = reader->GetValueFloat(2);
    m_FirstPosition.x = reader->GetValueFloat(1);
    m_Destination.z = reader->GetValueFloat(6);
    m_Destination.y = reader->GetValueFloat(5);
    m_Destination.x = reader->GetValueFloat(4);
    m_Range = (float)reader->GetValueInt(7);             // read as an int
    if (!reader->IsValueEmpty(8))
        m_StartFollowing = reader->GetValueBool(8) ? 1 : 0;
    if (reader->IsValueEmpty(9))
        return;
    if (_stricmp(reader->GetValueString(9), "NORMAL") == 0)
    {
        m_Priority = 1;
        return;
    }
    if (_stricmp(reader->GetValueString(9), "ALWAYS_EXECUTE") == 0)
        m_Priority = 0;
}

// FUN_06f0a030. Values 2, 1, 3 are read in that order (no side effect).
// Destination (+0x130) is left as the ctor left it (not written).
void CMbDockGuide::Parse(INIReader* reader)
{
    m_TargetName = reader->GetValueString(0);                         // FUN_06ea9f40 clamp
    float const y = reader->GetValueFloat(2);
    float const x = reader->GetValueFloat(1);
    float const z = reader->GetValueFloat(3);
    m_FirstPosition = {x, y, z};
    m_DockTargetID = pub::GetNicknameID(reader->GetValueString(4));
    m_Range = reader->GetValueFloat(5);
}

// FUN_06f065e0. The new object gets an extra local reference (smart
// pointer) and one for the list (the node copy AddRefs); both local references are released
// afterwards, so the list holds the one reference. The Type is written a second time after the
// ctor (5 / 6); Line = get_line_ptr() (FUN_06f0dfa0 for the goto guide, the inlined
// FUN_06ea9f40 copy for the dock guide: same clamp), then Parse (slot +0x0c).
void __cdecl LoadMetaBehavior(INIReader* reader, std::list<CMetaBehavior*>* list,
                              unsigned int* outNickname)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            *outNickname = CreateID(reader->GetValueString());
            continue;
        }
        if (reader->IsValue("system"))
            continue;

        CMetaBehavior* created = nullptr;
        int type = 0;
        if (_stricmp(reader->GetNamePtr(), "MB_GOTOGUIDE") == 0)
        {
            created = new CMbGotoGuide();
            type = GUIDE_TYPE_GOTO;
        }
        else if (_stricmp(reader->GetNamePtr(), "MB_DOCKGUIDE") == 0)
        {
            created = new CMbDockGuide();
            type = GUIDE_TYPE_DOCK;
        }
        else
        {
            continue;
        }
        // The local handle (EH states 2 / 4 of 06f065e0) takes a reference of its own.
        RefHandle<CMetaBehavior> behavior;
        behavior = created;
        behavior->AddRef();
        behavior->m_Type = type;
        behavior->m_Line = reader->GetLinePtr();
        behavior->Parse(reader);
        list->push_back(behavior);                                     // FUN_06f1e390
        behavior->AddRef();
        created->Release();
    }
}

// ---------------------------------------------------------------------------------------
// CreateGuide
// ---------------------------------------------------------------------------------------

// FUN_06f05f00. By Desc->Type (allocation sizes): 1 nothing (0x28), 2 trade (0x34,
// FUN_06f06fe0), 3 patrol_path (0x34, FUN_06f0aa40, PatrolGuides.cpp), 4 wander (0x3c),
// 5 goto (0x1b0, FUN_06f07ef0), 6 dock (0x1b8, FUN_06f0a270); anything else gives null.
// The extra Release after the swap leaves the fresh guide at RefCount 1 held by *InOut.
// Returns *InOut != null.
bool __cdecl CreateGuide(CGuideDescBase* desc, CContentGuide** inOutGuide)
{
    CContentGuide* guide = nullptr;
    switch (desc->m_Type)
    {
    case GUIDE_TYPE_NOTHING:
        guide = new CNothingGuide(static_cast<CGuideDesc const*>(desc));
        break;
    case GUIDE_TYPE_TRADE:
        guide = new CTradeGuide(static_cast<CGuideDesc const*>(desc));
        break;
    case GUIDE_TYPE_PATROL_PATH:
        guide = new CPatrolGuide(static_cast<CGuideDesc const*>(desc));
        break;
    case GUIDE_TYPE_WANDER:
        guide = new CWanderGuide(static_cast<CGuideDesc const*>(desc));
        break;
    case GUIDE_TYPE_GOTO:
        guide = new CGotoGuide(static_cast<CMbGotoGuide const*>(desc));
        break;
    case GUIDE_TYPE_DOCK:
        guide = new CDockGuide(static_cast<CMbDockGuide const*>(desc));
        break;
    default:
        break;
    }

    if (*inOutGuide != guide)
    {
        if (*inOutGuide != nullptr)
        {
            (*inOutGuide)->Release();
            *inOutGuide = nullptr;
        }
        *inOutGuide = guide;
        if (guide == nullptr)
            return false;
        guide->AddRef();
    }
    if (*inOutGuide != nullptr)
        (*inOutGuide)->Release();
    return *inOutGuide != nullptr;
}

// ---------------------------------------------------------------------------------------
// Target guide (06fb81d8)
// ---------------------------------------------------------------------------------------

CTargetGuide::CTargetGuide(CGuideDesc const* desc)
    : CContentGuide(desc)
{
    desc->GetTargets(&m_OriginID, &m_DestinationID, &m_OriginBase, &m_DestinationBase);   // FUN_06f062d0
}

// 06ebf720.
void CTargetGuide::Reset()
{
}

// LAB_06f068f0.
void CTargetGuide::GetTargets(unsigned int* outID1, unsigned int* outID2,
                              CContentBase** outBase1, CContentBase** outBase2)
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

// LAB_06f068d0.
void CTargetGuide::SwapTargets()
{
    unsigned int const id1 = m_OriginID;
    CContentBase* const base1 = m_OriginBase;
    m_OriginID = m_DestinationID;
    m_OriginBase = m_DestinationBase;
    m_DestinationID = id1;
    m_DestinationBase = base1;
}

// FUN_06f06a50: a 20..30 s delay; retail converts the seconds through an int64 into the
// float argument of SetDelay (FUN_06f27940).
void CTargetGuide::IssueDelayDirective()
{
    RefHandle<CObjListDirective> directive;
    CreateObjListDirective(OBJLIST_DELAY, &directive.pointer);                      // FUN_06f24870
    int const seconds = RandomIndex(11) + 20;
    CObjListDelay* delay = static_cast<CObjListDelay*>(directive.pointer);
    delay->SetDelay((float)(long long)seconds);
    delay->m_Op.m_Priority = 1;                                             // [dir+0x114]
    IssueOnlyDirective(m_Ship, directive);
}

// FUN_06f069c0: factory 0x15 without a setter.
void CTargetGuide::IssueLaunchDirective()
{
    RefHandle<CObjListDirective> directive;
    CreateObjListDirective(OBJLIST_LAUNCH, &directive.pointer);
    static_cast<CObjListLaunch*>(directive.pointer)->SetOpPriority(1);
    IssueOnlyDirective(m_Ship, directive);
}

// FUN_06f06920.
void CTargetGuide::IssueDockDirective()
{
    RefHandle<CObjListDirective> directive;
    CreateObjListDirective(OBJLIST_DOCK, &directive.pointer);
    unsigned int const zero = 0;                                        // DAT_06fb80e4
    CObjListDock* dock = static_cast<CObjListDock*>(directive.pointer);
    dock->SetTarget(&m_DestinationID, &zero);                                 // FUN_06f276f0
    dock->SetOpPriority(1);
    IssueOnlyDirective(m_Ship, directive);
}

// LAB_06f06b20. The two squared distances are rounded to float before the compare; the
// first target wins only when strictly nearer (not on NaN). The directive
// list is built for the nearer target (Range 2500, flags 1) only to read its first directive;
// taking the first target swaps the targets. The list is released afterwards.
bool CTargetGuide::RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                          Vector& outPosition, unsigned int& outParam,
                                          float& outFloat)
{
    if (m_OriginID == 0 || m_DestinationID == 0)
        return false;

    Vector position1;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_OriginID, position1, orientation);
    Vector const delta1 = SubtractVectors(GetShipPosition(m_Ship), position1);   // 06f06b81
    float const distance1 = (float)(
        ((double)delta1.z * delta1.z + (double)delta1.y * delta1.y) +
        (double)delta1.x * delta1.x);

    Vector position2;
    pub::SpaceObj::GetLocation(m_DestinationID, position2, orientation);
    Vector const delta2 = SubtractVectors(GetShipPosition(m_Ship), position2);   // 06f06bd1
    float const distance2 = (float)(
        ((double)delta2.z * delta2.z + (double)delta2.y * delta2.y) +
        (double)delta2.x * delta2.x);

    MissionDirectiveList directives;                                   // FUN_06f93460
    float const range = 2500.0f;
    if (distance1 < distance2)
    {
        Vector const shipPosition = GetShipPosition(m_Ship);
        BuildPathDirectives(m_Ship->GetSystem(), &shipPosition, &position1, &directives.m_Items, 1,
                            &range);
        SwapTargets();
    }
    else
    {
        Vector const shipPosition = GetShipPosition(m_Ship);
        BuildPathDirectives(m_Ship->GetSystem(), &shipPosition, &position2, &directives.m_Items, 1,
                            &range);
    }
    if (directives.m_Items.empty())
        return false;

    // As retail, the front is held in a ref-holding local (raw store + AddRef), and the type
    // 5 / 0x13 branches take a second, typed copy before both are released, then the list.
    RefHandle<CObjListDirective> first;
    first = directives.m_Items.front();
    if (first.pointer != nullptr)
        first->AddRef();
    int const type = first->GetType();
    if (type == OBJLIST_GOTO_VEC)
    {
        RefHandle<CObjListDirective> typed(first);
        outType = pub::AI::CContentCallback::FLEE_DEST_POINT;
        outPosition = static_cast<CObjListGotoVec*>(typed.pointer)->m_Op.m_Destination;   // +0x11c
        outFloat = 2000.0f;
        return true;
    }
    if (type != OBJLIST_DOCK)
        return false;

    RefHandle<CObjListDirective> typed(first);
    outType = pub::AI::CContentCallback::FLEE_DEST_DOCK;
    outParam = static_cast<CObjListDock*>(typed.pointer)->GetOp().m_DockObjectID;       // +0x118
    return true;
}

// ---------------------------------------------------------------------------------------
// Type 1: nothing (06fb8188)
// ---------------------------------------------------------------------------------------

// CreateGuide case 1: the Delay directive is built with the directive's own ctor (FUN_06f06e50:
// base, DirectiveDelayOp, vtable 06fb82f8 - the factory's case 1) and assigned through
// FUN_06f0de80, which AddRefs it: the creation reference is never released, so the
// directive keeps one reference more than the guide's (retail leak, kept). +0x24 is a
// ref-holding member (released on CreateGuide's unwind path).
CNothingGuide::CNothingGuide(CGuideDesc const* desc)
    : CTargetGuide(desc)
{
    CObjListDelay* delay = new CObjListDelay();
    AssignDirective(&m_DelayDirective.pointer, delay);
    static_cast<CObjListDelay*>(m_DelayDirective.pointer)->SetDelay(10000.0f);    // 0x461c4000
    static_cast<CObjListDelay*>(m_DelayDirective.pointer)->m_Op.m_Priority = 1;
}

// Clone body 06f06f46: the source's directive copied with AddRef (the holder's copy).
CNothingGuide::CNothingGuide(CNothingGuide const& other)
    : CTargetGuide(other)
    , m_DelayDirective(other.m_DelayDirective)
{
}

// FUN_06f06e00: +0x24 released when set and cleared (the member's destructor).
CNothingGuide::~CNothingGuide() = default;

// FUN_06f06ed0.
CContentGuide* CNothingGuide::Clone()
{
    return new CNothingGuide(*this);
}

// FUN_06f06fa0.
void CNothingGuide::Start()
{
    IssueOnlyDirective(m_Ship, m_DelayDirective);
}

// LAB_06f0af30.
void CNothingGuide::OnDirectivesDone(int completedBehavior, int directiveResult)
{
    (void)completedBehavior;
    (void)directiveResult;
    Start();
}

// ---------------------------------------------------------------------------------------
// Routes (06fb839c / 06fb8384)
// ---------------------------------------------------------------------------------------

// LAB_06f070f0 (RET 8).
int CGuideRoute::HandleEvent(pub::Controller::Message msgID, void const* parms)
{
    (void)msgID;
    (void)parms;
    return GetStatus();
}

// LAB_06f07100 (RET 4).
void CGuideRoute::SetShip(CContentNpcShip* inShip)
{
    m_Ship = inShip;
}

// LAB_06f07750: everything copied but +0x1c, which is zeroed.
CGuideRoute* CTradeRoute::Clone()
{
    CTradeRoute* copy = new CTradeRoute(*this);
    copy->Field_0x1c = 0;
    return copy;
}

// 06ee9e10.
int CTradeRoute::GetType()
{
    return GUIDE_ROUTE_TRADE;
}

// LAB_06f07110.
int CTradeRoute::GetStatus()
{
    return m_State == TRADE_ROUTE_DONE ? GUIDE_ROUTE_FINISHED : GUIDE_ROUTE_BUSY;
}

// LAB_06f077b0 (RET 4). As retail, a State above 4 spins the loop forever.
int CTradeRoute::Update(std::list<CObjListDirective*>* out)
{
    for (;;)
    {
        switch (m_State)
        {
        case TRADE_ROUTE_START:
        {
            Vector const shipPosition = GetShipPosition(m_Ship);
            BuildPathDirectives(m_Ship->GetSystem(), &shipPosition, &m_Center, out, 1, &m_Range);
            if (out->empty())
            {
                m_State = TRADE_ROUTE_DONE;
                return GetStatus();
            }
            int const type = out->front()->GetType();
            if (type == OBJLIST_GOTO_VEC)
                m_State = TRADE_ROUTE_GOTO;
            else
                m_State = type == OBJLIST_DOCK ? TRADE_ROUTE_DOCK : TRADE_ROUTE_GOTO;
            return GetStatus();
        }
        case TRADE_ROUTE_GOTO:
        {
            CObjListDirective** active = m_Ship->GetActiveDirectiveSlot();
            Vector from;
            if ((*active)->GetType() == OBJLIST_GOTO_VEC)
                from = static_cast<CObjListGotoVec*>(*active)->m_Op.m_Destination;   // +0x11c
            else
                from = GetShipPosition(m_Ship);
            BuildPathDirectives(m_Ship->GetSystem(), &from, &m_Center, out, 1, &m_Range);
            if (out->empty())
            {
                m_State = TRADE_ROUTE_DONE;
                return GetStatus();
            }
            int const type = out->front()->GetType();
            if (type == OBJLIST_GOTO_VEC)
                m_State = TRADE_ROUTE_GOTO;
            else if (type == OBJLIST_DOCK)
                m_State = TRADE_ROUTE_DOCK;
            return GetStatus();
        }
        case TRADE_ROUTE_DOCK:
            m_State = TRADE_ROUTE_FORMATION_WAIT;
            continue;
        case TRADE_ROUTE_FORMATION_WAIT:
            if (AddFormationWaitDirective(out))
                return GetStatus();
            m_State = TRADE_ROUTE_GOTO;
            continue;
        case TRADE_ROUTE_DONE:
            return GetStatus();
        default:
            continue;
        }
    }
}

// FUN_06f07950.
bool CTradeRoute::AddFormationWaitDirective(std::list<CObjListDirective*>* out)
{
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, m_Ship->GetFormationID());               // FUN_06f66220
    for (std::vector<CContentShipBase*>::iterator it = members.begin(); it != members.end(); ++it)
    {
        if ((*it)->GetSpaceObjID() == m_Ship->GetSpaceObjID())
            continue;
        if (!(*it)->IsInTradeLane())                                      // FUN_06f57710
            continue;
        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_DELAY, &directive.pointer);
        CObjListDelay* delay = static_cast<CObjListDelay*>(directive.pointer);
        delay->SetDelay(1.0f);
        delay->m_Op.m_Priority = 1;
        out->push_back(directive.pointer);                              // FUN_06f1e390 + AddRef
        directive->AddRef();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------
// Type 2: trade (06fb8330)
// ---------------------------------------------------------------------------------------

// FUN_06f06fe0. The route (0x20): Ship = Desc->Ship, State 0, Center =
// the GetRadius centre of m_DestinationID, Range = its radius + DAT_06fb83b4 (3000), +0x1c = 0.
CTradeGuide::CTradeGuide(CGuideDesc const* desc)
    : CTargetGuide(desc)
    , m_TradeGood(desc->m_TradeGood)
    , m_ReturnGood(desc->m_ReturnGood)
{
    float radius;
    Vector radiusCenter;
    pub::SpaceObj::GetRadius(m_DestinationID, radius, radiusCenter);
    CTradeRoute* newRoute = new CTradeRoute();
    newRoute->m_Ship = desc->m_Ship;
    newRoute->m_State = 0;
    newRoute->m_Center = radiusCenter;
    newRoute->m_Range = radius + 3000.0f;
    newRoute->Field_0x1c = 0;
    m_Route = newRoute;
}

CTradeGuide::CTradeGuide(CTradeGuide const& other)
    : CTargetGuide(other)
    , m_State(other.m_State)
    , m_TradeGood(other.m_TradeGood)
    , m_ReturnGood(other.m_ReturnGood)
{
    m_Route = other.m_Route != nullptr ? static_cast<CTradeRoute*>(other.m_Route->Clone()) : nullptr;
}

CTradeGuide::~CTradeGuide()
{
    delete m_Route;                                                       // FUN_06fa8fe0
}

// FUN_06f07180.
CContentGuide* CTradeGuide::Clone()
{
    return new CTradeGuide(*this);
}

// FUN_06f07240. Retail also builds an outer local directive list that nothing fills and tears
// it down on the way out; the port keeps it as the same local. A State above 3 spins the loop
// as in retail.
void CTradeGuide::Start()
{
    MissionDirectiveList unusedDirectives;
    for (;;)
    {
        switch (m_State)
        {
        case TRADE_GUIDE_ROUTE:
        {
            MissionDirectiveList next;
            if (m_Route->Update(&next.m_Items) == GUIDE_ROUTE_FINISHED)
            {
                m_State = TRADE_GUIDE_DOCK;
                continue;
            }
            m_Ship->SetDirectives(&next.m_Items, 0);                        // FUN_06f57840
            return;
        }
        case TRADE_GUIDE_DOCK:
            IssueDockDirective();
            m_State = TRADE_GUIDE_DOCKING;
            return;
        case TRADE_GUIDE_DOCKING:
        {
            unsigned int const shipID = m_Ship->GetSpaceObjID();
            unsigned int dockTarget;
            int dockIndex;
            if (GetShipDockingTarget(&shipID, &dockTarget, &dockIndex, nullptr))   // FUN_06f6eca0
            {
                IssueDelayDirective();
                m_State = TRADE_GUIDE_LAUNCH;
                return;
            }
            SwapTargets();
            m_State = TRADE_GUIDE_ROUTE;
            continue;
        }
        case TRADE_GUIDE_LAUNCH:
            IssueLaunchDirective();
            SwapTargets();
            m_State = TRADE_GUIDE_ROUTE;
            continue;
        default:
            continue;
        }
    }
}

// LAB_06f061a0: +0x24 = 0.
void CTradeGuide::Reset()
{
    m_State = TRADE_GUIDE_ROUTE;
}

// LAB_06f0af30.
void CTradeGuide::OnDirectivesDone(int completedBehavior, int directiveResult)
{
    (void)completedBehavior;
    (void)directiveResult;
    Start();
}

// LAB_06f07120.
void CTradeGuide::SetShip(CContentNpcShip* inShip)
{
    m_Ship = inShip;
    m_Route->SetShip(inShip);
}

// LAB_06f07140.
unsigned int CTradeGuide::GetTradeGood()
{
    return m_TradeGood;
}

// LAB_06f07150.
unsigned int CTradeGuide::GetReturnGood()
{
    return m_ReturnGood;
}

// LAB_06f076c0: goods and targets swapped; the route aims at the new
// m_DestinationID: Center = its GetLocation position (the GetRadius centre is fetched and unused),
// Range = its radius + 3000, State 0.
void CTradeGuide::SwapTargets()
{
    unsigned int const good = m_TradeGood;
    m_TradeGood = m_ReturnGood;
    m_ReturnGood = good;
    CTargetGuide::SwapTargets();

    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_DestinationID, position, orientation);
    float radius;
    Vector radiusCenter;
    pub::SpaceObj::GetRadius(m_DestinationID, radius, radiusCenter);
    m_Route->m_Range = radius + 3000.0f;                                    // DAT_06fb83b4
    m_Route->m_Center = position;
    m_Route->m_State = 0;
}

// FUN_06f07470. Legs to m_DestinationID (flags 1, range 1500, seventh argument 1). No legs, or a
// free first leg: dock type 2 at m_DestinationID. A lane first leg: within 10000 (DAT_06fd0648,
// not greater, so NaN counts as within) of its first ring -> type 2 at that ring; else type 3
// towards it: the unit direction times 10000 (x / y rounded to float after the
// normalisation, z kept on the x87 stack), OutFloat 500. Retail does not add the ship
// position (06f075dc-06f0761a), so FleeBehavior's point goto headed 10000 from the system
// origin; the port adds it, as the patrol route's flee does.
bool CTradeGuide::RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                         Vector& outPosition, unsigned int& outParam,
                                         float& outFloat)
{
    std::list<NNPathLeg> legs;                                         // FUN_06f93640
    Vector const shipPosition = GetShipPosition(m_Ship);
    Vector targetPosition;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_DestinationID, targetPosition, orientation);
    float const range = 1500.0f;
    BuildNNPath(m_Ship->GetSystem(), &shipPosition, &targetPosition, &legs, 1, &range, 1);

    if (legs.empty() || legs.front().kind == NN_PATH_LEG_FLIGHT)
    {
        outType = pub::AI::CContentCallback::FLEE_DEST_DOCK;
        outParam = m_DestinationID;
        return true;
    }

    NNPathLeg const& first = legs.front();
    Vector ringPosition;
    Matrix ringOrientation;
    pub::SpaceObj::GetLocation(first.objectA, ringPosition, ringOrientation);
    double const dz = (double)ringPosition.z - shipPosition.z;
    float const dy = (float)((double)ringPosition.y - shipPosition.y);
    float const dx = (float)((double)ringPosition.x - shipPosition.x);
    double const lengthSquared =
        ((double)dx * dx + (double)dy * dy) + dz * dz;
    if (!(lengthSquared > g_GuideLaneEntryRangeSquared))
    {
        outType = pub::AI::CContentCallback::FLEE_DEST_DOCK;
        outParam = first.objectA;
        return true;
    }

    float const inverse = (float)(1.0 / std::sqrt(lengthSquared));
    float const nx = (float)((double)dx * inverse);
    float const ny = (float)((double)dy * inverse);
    double const nz = dz * inverse;
    // Retail stores the scaled direction itself (06f075dc..06f0761a), which FleeBehavior reads
    // as an absolute point 10000 from the system origin; the port adds the ship's position, as
    // the patrol route's flee (LAB_06f0bc40) does.
    float const sx = (float)((double)nx * 10000.0);
    float const sy = (float)((double)ny * 10000.0);
    float const sz = (float)(nz * 10000.0);
    outPosition.x = (float)((double)sx + shipPosition.x);
    outPosition.y = (float)((double)sy + shipPosition.y);
    outPosition.z = (float)((double)sz + shipPosition.z);
    outType = pub::AI::CContentCallback::FLEE_DEST_POINT;
    outFloat = 500.0f;
    return true;
}

// ---------------------------------------------------------------------------------------
// Type 4: wander (06fb8138)
// ---------------------------------------------------------------------------------------

// CreateGuide case 4 (06f06051): +0x24 = 0, +0x28 = 0 (FUN_06f0de80 with null),
// +0x2c = Desc->m_WanderZone, +0x30 / +0x34 / +0x38 = 1500 / 3000 / 500.
CWanderGuide::CWanderGuide(CGuideDesc const* desc)
    : CTargetGuide(desc)
    , m_Zone(desc->m_WanderZone)
{
}

// Clone body: +0x28 copied and AddRef'ed when set (the holder's copy).
CWanderGuide::CWanderGuide(CWanderGuide const& other)
    : CTargetGuide(other)
    , m_State(other.m_State)
    , m_Directive(other.m_Directive)
    , m_Zone(other.m_Zone)
    , m_MinRange(other.m_MinRange)
    , m_MaxRange(other.m_MaxRange)
    , m_Height(other.m_Height)
{
}

// FUN_06f0b300: +0x28 released when set and cleared (the member's destructor).
CWanderGuide::~CWanderGuide() = default;

// FUN_06f0b350.
CContentGuide* CWanderGuide::Clone()
{
    return new CWanderGuide(*this);
}

// LAB_06f061a0: +0x24 = 0.
void CWanderGuide::Reset()
{
    m_State = 0;
}

// LAB_06f0af30.
void CWanderGuide::OnDirectivesDone(int completedBehavior, int directiveResult)
{
    (void)completedBehavior;
    (void)directiveResult;
    Start();
}

// LAB_06f0b410.
//   An obstacle near the ship (FindObstacleCenter, range DAT_06fce590): a GotoVec 200 away
//   from its centre (range 100).
//   Else 16 candidate points around (ship x, Height, ship z) (PickPointsAround with
//   m_MinRange / MaxRange), tried from a random start index, each index once: a point is taken
//   when it lies in the zone (ClassifyPoint < 1.0) or there is no zone, and the segment to it
//   is clear (IsSegmentClear). Found: a GotoVec to it (range 500); a m_MinRange below 1500 is
//   reset to 1500 / 3000.
//   None found: m_MinRange > 100 -> a 0.5 s Delay and both ranges halved; else the ranges are
//   reset and, with a zone, a GotoVec towards the zone (its position when within 1000,
//   else 1000 towards it; range 250).
//   Each new directive replaces +0x28 (FUN_06f0de80); the tail hands +0x28 to the ship as its
//   only directive (also when nothing new was made).
void CWanderGuide::Start()
{
    if (m_State == 0)
        m_State = 1;

    Vector const shipPosition = GetShipPosition(m_Ship);
    CSystemInfo* system = m_Ship->GetSystem();
    Vector obstacle;
    if (FindObstacleCenter(system->GetSystemID(), shipPosition, g_WanderObstacleRange, &obstacle))
    {
        Vector away = SubtractVectors(shipPosition, obstacle);         // 06f0b4a5
        double const length = std::sqrt(                                // FUN_06f0bb50
            ((double)away.x * away.x + (double)away.y * away.y) +
            (double)away.z * away.z);
        double const inverse = 1.0 / length;
        double const x = away.x * inverse;
        away.y = (float)(away.y * inverse);
        away.z = (float)(away.z * inverse);
        away.x = (float)(x * 200.0);                         // DAT_06fb8578
        away.y = (float)((double)away.y * 200.0);
        away.z = (float)((double)away.z * 200.0);

        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &newObject.pointer);
        Vector const destination = Add(shipPosition, away);             // FUN_06f0bb80
        CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(newObject.pointer);
        objListGotoVec->SetDestination(&destination, 100.0f, -1.0f, 0, false, false);   // FUN_06f26460
        objListGotoVec->m_Op.m_GotoCruise = 0;
        objListGotoVec->m_Op.m_GotoNoCruise = 1;
        objListGotoVec->m_Op.m_FlyThrough = 1;
        objListGotoVec->m_Op.m_Priority = 1;
        AssignDirective(&m_Directive.pointer, newObject);
        IssueOnlyDirective(m_Ship, m_Directive);
        return;
    }

    Vector center;
    center.x = shipPosition.x;
    center.y = m_Height;
    center.z = shipPosition.z;
    Vector points[16];
    PickPointsAround(&center, &m_MinRange, m_MaxRange, points);             // FUN_06f61430

    std::vector<int> used;
    used.reserve(16);
    bool found = false;
    Vector destination = {};
    for (unsigned int attempt = 0; attempt < 16; ++attempt)
    {
        int index = RandomIndex(16);
        for (;;)
        {
            bool seen = false;
            for (std::vector<int>::iterator it = used.begin(); it != used.end(); ++it)
            {
                if (*it == (index & 0xf))
                {
                    seen = true;
                    break;
                }
            }
            if (!seen)
                break;
            ++index;
        }
        index &= 0xf;
        used.push_back(index);                                          // FUN_06eb5770

        if (m_Zone != nullptr && !(pub::Zone::ClassifyPoint(*m_Zone, points[index]) < 1.0f))
            continue;
        if (IsSegmentClear(&shipPosition, &points[index], m_Ship->GetSystem()))
        {
            found = true;
            destination = points[index];
            break;
        }
    }

    if (found)
    {
        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &newObject.pointer);
        CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(newObject.pointer);
        objListGotoVec->SetDestination(&destination, 500.0f, -1.0f, 0, false, false);
        objListGotoVec->m_Op.m_GotoCruise = 0;
        objListGotoVec->m_Op.m_GotoNoCruise = 1;
        objListGotoVec->m_Op.m_FlyThrough = 1;
        objListGotoVec->m_Op.m_Priority = 1;
        AssignDirective(&m_Directive.pointer, newObject);
        if (m_MinRange < 1500.0f)
        {
            m_MaxRange = 3000.0f;
            m_MinRange = 1500.0f;
        }
    }
    else if (m_MinRange > 100.0f)
    {
        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_DELAY, &newObject.pointer);
        CObjListDelay* delay = static_cast<CObjListDelay*>(newObject.pointer);
        delay->SetDelay(0.5f);
        delay->m_Op.m_Priority = 1;
        AssignDirective(&m_Directive.pointer, newObject);
        m_MinRange = (float)(m_MinRange * 0.5);                  // DAT_06fb74e0 (double)
        m_MaxRange = (float)(m_MaxRange * 0.5);
    }
    else
    {
        m_MaxRange = 3000.0f;
        m_MinRange = 1500.0f;
        if (m_Zone != nullptr)
        {
            Vector const zonePosition = pub::Zone::GetPos(*m_Zone);
            Vector toward;
            toward.x = zonePosition.x - shipPosition.x;
            toward.y = zonePosition.y - shipPosition.y;
            toward.z = zonePosition.z - shipPosition.z;
            double const lengthSquared =
                ((double)toward.z * toward.z + (double)toward.y * toward.y) +
                (double)toward.x * toward.x;
            Vector target;
            if (!(lengthSquared > 1000000.0))                           // DAT_06fb8570
            {
                target = zonePosition;
            }
            else
            {
                double const inverse = 1.0 / std::sqrt(lengthSquared);
                double const x = toward.x * inverse;
                toward.y = (float)(toward.y * inverse);
                toward.z = (float)(toward.z * inverse);
                toward.x = (float)(x * 1000.0);              // DAT_06fb856c
                toward.y = (float)((double)toward.y * 1000.0);
                double const z = (double)toward.z * 1000.0;
                toward.z = (float)z;
                target.x = (float)((double)shipPosition.x + toward.x);
                target.y = (float)((double)toward.y + shipPosition.y);
                target.z = (float)(z + shipPosition.z);
            }

            RefHandle<CObjListDirective> newObject;
            CreateObjListDirective(OBJLIST_GOTO_VEC, &newObject.pointer);
            CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(newObject.pointer);
            objListGotoVec->SetDestination(&target, 250.0f, -1.0f, 0, false, false);
            objListGotoVec->m_Op.m_GotoCruise = 0;
            objListGotoVec->m_Op.m_GotoNoCruise = 1;
            objListGotoVec->m_Op.m_FlyThrough = 1;
            objListGotoVec->m_Op.m_Priority = 1;
            AssignDirective(&m_Directive.pointer, newObject);
        }
    }

    IssueOnlyDirective(m_Ship, m_Directive);
}

// FUN_06f06260 (RET 0x10). The class list is copied
// for each FindTargetBase call (FUN_06eb35b0 into the by-value argument).
void CGuideDesc::SetTargets(unsigned int const* id1, unsigned int const* id2,
                            std::vector<unsigned int> const* classIDs, int const* rep)
{
    m_OriginID = *id1;
    m_DestinationID = *id2;
    m_OriginBase = FindTargetBase(id1, *classIDs, rep);
    m_DestinationBase = FindTargetBase(id2, *classIDs, rep);
}

// FUN_06f06300 (RET 0x18).
CContentBase* CGuideDesc::FindTargetBase(unsigned int const* objectID,
                                         std::vector<unsigned int> classIDs, int const* rep)
{
    (void)classIDs;                                         // freed at 06f064fd, never read
    unsigned int baseID = 0;
    unsigned int type;
    pub::SpaceObj::GetType(*objectID, type);
    if ((type & OBJ_JUMP_GATE) != 0)
    {
        // Through a jump object, a random base of the destination system
        // that accepts the ship's affiliation (rejected ones leave the list).
        unsigned int systemID;
        unsigned int jumpTarget;
        pub::SpaceObj::GetJumpTarget(*objectID, systemID, jumpTarget);
        unsigned int bases[0x14];
        unsigned int count = 0;
        pub::GetBases(systemID, bases, 0x14, count);
        std::vector<unsigned int> candidates;
        candidates.reserve(count);
        for (unsigned int index = 0; index < count; ++index)
            candidates.push_back(bases[index]);                                 // FUN_06f937c0
        while (!candidates.empty() && baseID == 0)
        {
            int const pick = RandomIndex((int)candidates.size());
            if (IsBaseOfAffiliation(rep, &candidates[(size_t)pick]))  // FUN_06f6cb60
                baseID = candidates[(size_t)pick];
            else
                candidates.erase(candidates.begin() + pick);
        }
    }
    else
    {
        pub::SpaceObj::GetDockingTarget(*objectID, baseID);
    }
    return FindContentBaseInfo(&baseID);                                        // FUN_06eac0c0
}
