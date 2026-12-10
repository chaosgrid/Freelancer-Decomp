// Implementation of the ship base class declared in ContentShipBase.h: the directive list (add,
// advance, restart, follow a leader's), damage tracking, and formation and trade lane state.
//
// Retail: Content.dll.

#include "ContentShipBase.h"
#include "SpaceSupport/DockQueues.h"
#include "Missions/MissionObjList.h"
#include "Missions/ObjListDirective.h"
#include "Core/ContentRef.h"
#include "Core/ContentPlayerState.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Server/Pub.h"

// The original leaves m_CurrentDirective unset (see ContentShipBase.h).
// Retail: 0x06f571a0
CContentShipBase::CContentShipBase(CContentShipParams const* params)
    : CContentSpaceObj(params)
    , m_ClassIDs(params->ClassIDs)
    , m_ShipArchID(params->ShipArchID)
    , m_FormationSlot(params->FormationSlot)
    , m_Formation(params->FormationArch)
    , m_FormationID(params->FormationID)
    , m_Priority(params->Priority)
    , m_ControllerID(params->ControllerID)
{
    m_CurrentDirective = m_Directives.Items.end();
}

// The members (queued directives released without a null check), then the CContentSpaceObj
// dtor, follow.
// Retail: 0x06f33d20
CContentShipBase::~CContentShipBase()
{
    if (m_ActiveDirective != nullptr)
    {
        m_ActiveDirective->Release();
        m_ActiveDirective = nullptr;
    }
}

// Retail: 0x06ea1480
bool CContentShipBase::IsNpcShip()
{
    return false;
}

// Retail: 0x06f33cf0
bool CContentShipBase::IsInCombat()
{
    return m_InCombat != 0;
}

// Retail: 0x06f57c30
CObjListDirective** CContentShipBase::GetActiveDirectiveSlot()
{
    return &m_ActiveDirective;
}

// Retail: 0x06f57c40
void CContentShipBase::ReleaseActiveDirective()
{
    if (m_ActiveDirective != nullptr)
    {
        m_ActiveDirective->Release();
        m_ActiveDirective = nullptr;
    }
}

// Both arguments unused.
// Retail: 0x06f57820
void CContentShipBase::OnDirectiveComplete(int completedBehavior, int directiveResult)
{
    (void)completedBehavior;
    (void)directiveResult;
    if (!m_Directives.Items.empty())
        AdvanceDirective();
}

// The handle is not null-tested; a failed GetRank leaves rank uninitialised.
// Retail: 0x06f33e40
int CContentShipBase::GetReputationRank() const
{
    int rep = ReputationHandle->GetReputation();
    float rank;
    pub::Reputation::GetRank(rep, rank);
    return (int)rank;
}

// Retail's local is uninitialised; the Server export writes it.
// Retail: 0x06f57150
unsigned int CContentShipBase::GetCargoHoldSize() const
{
    unsigned int size = 0;
    pub::GetCargoHoldSize(m_ShipArchID, size);
    return size;
}

// Retail: 0x06f57170
unsigned int CContentShipBase::GetCargoSpaceOccupied() const
{
    unsigned int occupied = 0;
    unsigned int id = SpaceObjID;
    pub::SpaceObj::GetCargoSpaceOccupied(id, occupied);
    return occupied;
}

// Retail: 0x06f57310
void CContentShipBase::AddDamage(unsigned int const* attackerID, float amount)
{
    unsigned int id = *attackerID;
    if ((id & ID_VALUE_MASK) == 0)
        return;
    for (std::vector<std::pair<unsigned int, float>>::iterator it = m_Damage.begin(); it != m_Damage.end(); ++it)
    {
        if (it->first == id)
        {
            it->second = amount + it->second;
            return;
        }
    }
    m_Damage.push_back(std::pair<unsigned int, float>(id, amount));
}

// The last entry with damage >= the current maximum wins (x87: unordered skips).
// Retail: 0x06f57500
void CContentShipBase::GetTopDamagers(unsigned int* outTopPlayer, unsigned int* outTopAny) const
{
    unsigned int topAny = 0;
    unsigned int topPlayer = 0;
    float maxAny = 0.0f;
    float maxPlayer = 0.0f;
    for (std::vector<std::pair<unsigned int, float>>::const_iterator it = m_Damage.begin(); it != m_Damage.end(); ++it)
    {
        if (FindContentPlayerStateByShip(&it->first) != nullptr && it->second >= maxPlayer)
        {
            maxPlayer = it->second;
            topPlayer = it->first;
        }
        if (it->second >= maxAny)
        {
            maxAny = it->second;
            topAny = it->first;
        }
    }
    *outTopPlayer = topPlayer;
    *outTopAny = topAny;
}

// Retail: 0x06f575a0
bool CContentShipBase::HasClassID(unsigned int const* classID) const
{
    for (std::vector<unsigned int>::const_iterator it = m_ClassIDs.begin(); it != m_ClassIDs.end(); ++it)
    {
        if (*it == *classID)
            return true;
    }
    return false;
}

// Retail: 0x06f575d0
bool CContentShipBase::IsInShipClass(unsigned int const* shipClassID) const
{
    std::vector<unsigned int>* members = FindShipClass(shipClassID);
    if (members == nullptr)
        return false;
    for (std::vector<unsigned int>::const_iterator it = members->begin(); it != members->end(); ++it)
    {
        if (HasClassID(&*it))
            return true;
    }
    return false;
}

// Used by the GCS combat conversation. The first member is read without a size test.
// Retail: 0x06f57640
CContentShipBase* CContentShipBase::GetFormationLeader()
{
    if (m_FormationSlot == 0 || m_FormationID == NO_FORMATION_ID)
        return this;
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, m_FormationID);
    return members.front();
}

// Retail: 0x06f576c0
void CContentShipBase::SetFormation(unsigned int inFormationID, unsigned int inFormationSlot,
                                    Formation* inFormation)
{
    m_FormationID = inFormationID;
    m_FormationSlot = inFormationSlot;
    m_Formation = inFormation;
}

// Retail: 0x06f576f0
void CContentShipBase::SetTradeLaneRings(unsigned int const* entryRing, unsigned int const* endRing)
{
    m_TradeLaneEntryRing = *entryRing;
    m_TradeLaneEndRing = *endRing;
}

// Retail: 0x06f57710
bool CContentShipBase::IsInTradeLane() const
{
    return m_TradeLaneEntryRing != 0;
}

// Retail: 0x06f57720
void CContentShipBase::GetTradeLaneRings(unsigned int* entryRing, unsigned int* endRing) const
{
    *entryRing = m_TradeLaneEntryRing;
    *endRing = m_TradeLaneEndRing;
}

// No null check on the released directives.
// Retail: 0x06f57740
void CContentShipBase::CancelDirectives()
{
    pub::AI::CDirectiveCancelOp op;
    pub::AI::SubmitDirective(SpaceObjID, &op);
    std::list<CObjListDirective*>& items = m_Directives.Items;
    for (std::list<CObjListDirective*>::iterator it = items.begin(); it != items.end(); ++it)
        (*it)->Release();
    std::list<CObjListDirective*>::iterator node = items.begin();
    while (node != items.end())
        node = items.erase(node);
    m_CurrentDirective = items.end();
}

// No null check.
// Retail: 0x06f577d0
void CContentShipBase::AddDirective(CObjListDirective* directive)
{
    m_Directives.Items.push_back(directive);
    directive->AddRef();
}

// No SetDirectivePriority here. The second release + clear pass over the now
// empty list is kept as in the original.
// Retail: 0x06f57840
void CContentShipBase::SetDirectives(std::list<CObjListDirective*> const* newList, int inPriority)
{
    m_Priority = inPriority;
    pub::AI::CDirectiveCancelOp op;
    pub::AI::SubmitDirective(SpaceObjID, &op);

    std::list<CObjListDirective*>& items = m_Directives.Items;
    for (std::list<CObjListDirective*>::iterator it = items.begin(); it != items.end(); ++it)
        (*it)->Release();
    items.clear();
    m_CurrentDirective = items.end();
    for (std::list<CObjListDirective*>::iterator it = items.begin(); it != items.end(); ++it)
        (*it)->Release();
    items.clear();

    if (newList != &items)
        items = *newList;

    for (std::list<CObjListDirective*>::iterator it = items.begin(); it != items.end(); ++it)
        (*it)->AddRef();
    m_CurrentDirective = items.end();
    AdvanceDirective();
}

// next is a ref-holding local, released on every exit.
// Retail: 0x06f57b00
void CContentShipBase::AdvanceDirective()
{
    RefHandle<CObjListDirective> next;
    std::list<CObjListDirective*>& items = m_Directives.Items;
    if (m_CurrentDirective != items.end())
    {
        if (*m_CurrentDirective != nullptr)
            (*m_CurrentDirective)->Release();
        m_CurrentDirective = items.erase(m_CurrentDirective);
        if (m_CurrentDirective == items.end() || *m_CurrentDirective == nullptr)
            return;
        next = *m_CurrentDirective;
        next->AddRef();
    }
    else
    {
        if (items.empty())
            return;
        m_CurrentDirective = items.begin();
        if (*m_CurrentDirective == nullptr)
            return;
        next = *m_CurrentDirective;
        next->AddRef();
    }

    if (m_ActiveDirective != nullptr)
    {
        m_ActiveDirective->Release();
        m_ActiveDirective = nullptr;
    }
    m_ActiveDirective = next;
    next->AddRef();
    if (!next->Execute(this))
        AdvanceDirective();
}

// Retail: 0x06f57c00
void CContentShipBase::RestartDirectives()
{
    m_CurrentDirective = m_Directives.Items.end();
    AdvanceDirective();
}

// Same double release + clear pass as SetDirectives. A leading OBJLIST_DOCK directive gets
// this ship's docking target written into it, although the directive object is shared with
// the leader.
// OBJLIST_DOCK is answered by two classes, CObjListDock and CObjListInstantTradelane, and the
// original writes the Dock fields at fixed offsets into either. For a
// CObjListInstantTradelane the last of them lies past the object; the port does not
// reproduce that heap write.
// Retail: 0x06f579c0
void CContentShipBase::FollowDirectivesOf(CContentShipBase* leader)
{
    pub::AI::CDirectiveCancelOp op;
    pub::AI::SubmitDirective(SpaceObjID, &op);

    std::list<CObjListDirective*>& items = m_Directives.Items;
    for (std::list<CObjListDirective*>::iterator it = items.begin(); it != items.end(); ++it)
        (*it)->Release();
    items.clear();
    m_CurrentDirective = items.end();
    for (std::list<CObjListDirective*>::iterator it = items.begin(); it != items.end(); ++it)
        (*it)->Release();
    items.clear();

    items = leader->m_Directives.Items;
    for (std::list<CObjListDirective*>::iterator it = items.begin(); it != items.end(); ++it)
        (*it)->AddRef();

    if (!items.empty() && items.front()->GetType() == OBJLIST_DOCK)
    {
        unsigned int ownID = SpaceObjID;
        int dockIndex = 0;
        CObjListDock* dock = dynamic_cast<CObjListDock*>(items.front());
        if (dock != nullptr)
        {
            if (GetShipDockingTarget(&ownID, &dock->Op.DockObjectID, &dockIndex, nullptr))
            {
                dock->Op.HasDockPortIndex = 1;
                dock->Op.DockPortIndex = dockIndex;
            }
        }
        else
        {
            CObjListInstantTradelane* lane =
                static_cast<CObjListInstantTradelane*>(items.front());
            if (GetShipDockingTarget(&ownID, &lane->Op.TradeLaneID, &dockIndex, nullptr))
                reinterpret_cast<unsigned char*>(&lane->Op.LaneSpeed)[0] = 1;
        }
    }

    m_CurrentDirective = items.end();
    AdvanceDirective();
}

// Retail: 0x06f14400
std::list<CObjListDirective*> CContentShipBase::CopyDirectives() const
{
    std::list<CObjListDirective*> copy = m_Directives.Items;
    for (std::list<CObjListDirective*>::iterator it = copy.begin(); it != copy.end(); ++it)
        (*it)->AddRef();
    return copy;
}

// Retail: 0x06f57c20
bool CContentShipBase::HasNoDirectives() const
{
    return m_Directives.Items.empty();
}

// Retail: 0x06f57c60
bool CContentShipBase::SubmitDirective(pub::AI::CBaseOp* op)
{
    return pub::AI::SubmitDirective(SpaceObjID, op) == 1;
}

// Retail: 0x06f57c80
int CContentShipBase::GetPriority() const
{
    return m_Priority;
}

// Retail: 0x06f57c90
void CContentShipBase::SetPriority(int const* inPriority)
{
    m_Priority = *inPriority;
    pub::AI::SetDirectivePriority(SpaceObjID, (pub::AI::DirectivePriority)(*inPriority));
}
