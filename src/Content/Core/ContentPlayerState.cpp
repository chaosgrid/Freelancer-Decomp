// Per-player content state: construction, the player ship, location tracking, save, rumors,
// vnpc records and the dock and tradelane access checks. See ContentPlayerState.h.
//
// Load, statistics and rank are in ContentPlayerStateLoad.cpp.
//
// Retail: Content.dll, TU46 (06f46940-06f4a780).

// 06f46940-06f46b20: TU46's own 16 static-ID initializers (DAT_06fd0c1c..DAT_06fd0be0),
// before the TU's other dynamic initializers (the player-state map DAT_06fd0bbc).
#include "StaticIDs.h"

#include "ContentPlayerState.h"
#include "SpaceSupport/GateLocks.h"
#include "Bases/BaseDB.h"
#include "ContentInternal.h"      // GetContentGameTime
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"   // pub::StateGraph::GetStateGraph
#include "Server/Pub.h"
#include "Server/Controller.h"

#include <algorithm>
#include <memory>

namespace
{
    // Retail DAT_06fd0bbc: map<PlayerId, player state*> (static init LAB_06f49a00). The
    // atexit dtor FUN_06f49a40 only frees the nodes: a state still in the map at unload is
    // never deleted. Logout (GameSupport msg 8) and FUN_06f002e0 are the only places that
    // delete a state.
    struct ContentPlayerStateMap : public std::map<unsigned int, std::unique_ptr<CContentPlayerState>>
    {
        ~ContentPlayerStateMap()
        {
            for (iterator it = begin(); it != end(); ++it)
                it->second.release();
        }
    };

    ContentPlayerStateMap g_ContentPlayerStates;

    // Retail DAT_06fd0c20: "FP7_system", re-read by FUN_06f478d0 on every call.
    unsigned int g_Fp7SystemID = 0;

    // Inline find-then-insert-at-end of FUN_06f478d0 / FUN_06f479b0.
    void AppendUnique(std::vector<unsigned int>& values, unsigned int value)
    {
        for (int index = 0; index < (int)values.size(); ++index)
        {
            if (values[index] == value)
                return;
        }
        values.push_back(value);
    }
}

// FUN_06eb6be0 (06eb6be0-06eb6bf6).
CContentPlayerStateBase::CContentPlayerStateBase()
    : m_Reputation(-1)
{
}

// FUN_06eb6bb0 (06eb6bb0-06eb6bd1). Retail does not initialise the out value; the Server
// export always writes it (0xffffffff on failure).
unsigned int CContentPlayerStateBase::GetAffiliation() const
{
    int handle = m_Reputation;
    unsigned int affiliation;
    pub::Reputation::GetAffiliation(handle, affiliation);
    return affiliation;
}

// FUN_06f33f80.
int CContentPlayerStateBase::GetReputation() const
{
    return m_Reputation;
}

// LAB_06f479a0. Never deletes: the map owns the object.
unsigned int CContentPlayerState::Release()
{
    --m_ReferenceCount;
    return m_ReferenceCount;
}

// FUN_06f46b90 (06f46b90-06f46d2f). -1.0f = DAT_06fb7d70.
CContentPlayerState::CContentPlayerState(unsigned int inPlayerID)
    : m_PlayerID(inPlayerID)
    , m_CanDock(1)
    , m_CanTradelane(1)
    , m_EncounterFlags(0)
    , m_MissionAreaTimeout(-1.0f)
    , m_LiveMissionID(0)
    , m_MissionNumber(0)
    , m_NextVendorOfferID(1)
    , m_ManeuverBehaviorID(0)
    , m_ManeuverTargetID(0)
{
    pub::Player::GetRep(m_PlayerID, m_Reputation);
}

// FUN_06f471d0 (06f471d0-06f472b6).
CContentPlayerShip::CContentPlayerShip(CContentPlayerShipParams const* params)
    : CContentShipBase(params)
{
    m_SpaceObjID = params->m_ShipID;

    // SetPersonalityParams with only the state graph set.
    pub::AI::CSetPersonalityParams op;
    op.m_SetPersonality = 0;
    op.m_StateGraphID = pub::StateGraph::GetStateGraph("PLAYER", pub::StateGraph::LEADER);
    op.m_ContentCallbackObject = nullptr;
    op.m_DirectiveCallbackObject = nullptr;
    pub::AI::SubmitState(m_SpaceObjID, &op);
}

// FUN_06f472e0 (06f472e0-06f47425): member and base dtors in the port.
CContentPlayerShip::~CContentPlayerShip()
{
}

// FUN_06f47430 (06f47430-06f47580).
void CContentPlayerShip::OnTargetChanged(unsigned int const* newTargetID)
{
    m_TargetID = *newTargetID;
    unsigned int type;
    pub::SpaceObj::GetType(*newTargetID, type);

    CContentPlayerState* owner = FindContentPlayerStateByShip(&m_SpaceObjID);
    if (owner == nullptr || (type & OBJ_CRUISER) == 0)
        return;

    // The hole and its jump target, each once, into holes_visited.
    std::vector<unsigned int>& holes = owner->m_Stats.m_HolesVisited;
    unsigned int hole = *newTargetID;
    if (std::find(holes.begin(), holes.end(), hole) == holes.end())
        holes.insert(holes.end(), hole);
    unsigned int jumpSystem = 0;
    unsigned int jumpObject = 0;
    pub::SpaceObj::GetJumpTarget(*newTargetID, jumpSystem, jumpObject);
    if (std::find(holes.begin(), holes.end(), jumpObject) == holes.end())
        holes.insert(holes.end(), jumpObject);
}

// FUN_06f47880 (06f47880-06f478a3).
void CContentPlayerState::SetShipObject(CContentPlayerShip* newShip)
{
    if (m_ShipObject != nullptr)
        delete m_ShipObject;
    m_ShipObject = newShip;
}

// FUN_06f478c0.
CSystemInfo* CContentPlayerState::GetSystemRecord() const
{
    return m_SystemRecord;
}

// FUN_06f47980 (06f47980-06f47983).
CContentBase* CContentPlayerState::GetBaseRecord() const
{
    return m_BaseRecord;
}

// FUN_06f478b0 (06f478b0-06f478bb).
unsigned int CContentPlayerState::GetSystemID() const
{
    if (m_SystemRecord == nullptr)
        return 0;
    return m_SystemRecord->m_SystemID;
}

// FUN_06f481e0 (06f481e0-06f481ed).
unsigned int CContentPlayerState::GetShipID() const
{
    if (m_ShipObject == nullptr)
        return 0;
    return m_ShipObject->m_SpaceObjID;
}

// FUN_06ef00d0 (TU27).
bool CContentPlayerState::HasShip() const
{
    return m_ShipObject != nullptr;
}

// FUN_06f47af0 (06f47af0-06f47b85, RET 4). The GetBasePosition result is ignored.
Vector* CContentPlayerState::GetPosition(Vector* out) const
{
    Vector position;
    position = {0.0f, 0.0f, 0.0f};
    if (m_ShipObject != nullptr)
    {
        m_ShipObject->GetPosition(&position);
    }
    else
    {
        unsigned int const baseID = m_BaseRecord != nullptr ? m_BaseRecord->m_BaseID : 0;
        unsigned int const systemID = m_SystemRecord != nullptr ? m_SystemRecord->m_SystemID : 0;
        pub::GF::GetBasePosition(systemID, baseID, position);
    }
    *out = position;
    return out;
}

// FUN_06f478d0 (06f478d0-06f47971).
void CContentPlayerState::OnSystemChange(unsigned int systemID)
{
    m_SystemRecord = FindSystemInfo(&systemID);                                 // FUN_06f75f30
    if (m_ShipObject != nullptr)
    {
        m_ShipObject->SetSystem(m_SystemRecord);                                  // FUN_06eb7090
    }

    if ((systemID & ID_VALUE_MASK) == 0)
        return;

    pub::GetSystemID(g_Fp7SystemID, "FP7_system");
    if (systemID == g_Fp7SystemID)
        return;

    AppendUnique(m_Stats.m_SystemsVisited, systemID);
}

// FUN_06f479b0 (06f479b0-06f47a2d).
void CContentPlayerState::OnBaseChange(unsigned int baseID)
{
    m_BaseRecord = FindContentBaseInfo(&baseID);
    if ((baseID & ID_VALUE_MASK) == 0)
        return;

    AppendUnique(m_Stats.m_BasesVisited, baseID);
}

// FUN_06f47b90.
void CContentPlayerState::SetLocation(unsigned int inLocationID)
{
    m_LocationID = inLocationID;
}

// FUN_06f49030 (06f49030-06f49082).
void CContentPlayerState::UpdateTime(float deltaTime)
{
    m_Stats.m_TotalTimePlayed = deltaTime + m_Stats.m_TotalTimePlayed;

    // -1.0f means idle; NaN goes on.
    if (m_MissionAreaTimeout == -1.0f)
        return;

    // Greater (or unordered) keeps counting; less or equal resets the countdown and bit 2.
    m_MissionAreaTimeout = m_MissionAreaTimeout - deltaTime;
    if (m_MissionAreaTimeout <= 0.0f)
    {
        m_MissionAreaTimeout = -1.0f;
        m_EncounterFlags &= ~(unsigned int)PLAYER_FLAG_MISSION_AREA;
    }
}

// FUN_06f481f0 (06f481f0-06f483cb).
void CContentPlayerState::Save(FILE* file)
{
    std::vector<unsigned int> gates;
    CollectContentGateLocks(m_PlayerID, gates);

    fprintf(file, "[%s]\n", "mPlayer");
    for (int index = 0; index < (int)gates.size(); ++index)
        fprintf(file, "%s = %u\n", "locked_gate", gates[index]);

    for (int index = 0; index < (int)m_Vnpcs.size(); ++index)
    {
        VnpcRecord const& record = m_Vnpcs[index];
        // Retail passes the uninitialized 0x40 stack buffer on a lookup miss too.
        char baseNickname[0x40];
        pub::GetBaseNickname(baseNickname, 0x40, record.baseID);
        IDString vnpcID;
        vnpcID.m_ID = record.npcID;
        fprintf(file, "%s = %u, %u, %u, %u ; %s, %s\n", "vnpc", record.baseID,
                record.npcID, record.talkCount, record.missionState, baseNickname,
                vnpcID.GetString());
    }

    for (int index = 0; index < (int)m_Rumors.size(); ++index)
        fprintf(file, "%s = %u, %u\n", "rumor", m_Rumors[index].rumorID, m_Rumors[index].count);

    fprintf(file, "%s = %d\n", "can_dock", m_CanDock != 0 ? 1 : 0);
    for (int index = 0; index < (int)m_DockExceptions.size(); ++index)
        fprintf(file, "%s = %u\n", "dock_exception", m_DockExceptions[index]);

    fprintf(file, "%s = %d\n", "can_tl", m_CanTradelane != 0 ? 1 : 0);
    for (int index = 0; index < (int)m_TradelaneExceptions.size(); ++index)
    {
        fprintf(file, "%s = %u, %u\n", "tlr_exception", m_TradelaneExceptions[index].firstRingID,
                m_TradelaneExceptions[index].secondRingID);
    }

    m_Stats.Save(file);
}

namespace
{
    // FUN_06f49210 / FUN_06f49270 / FUN_06f492d0 body: map::find, value or 0.
    int FindMissionCount(std::map<unsigned char, int> const& counts, unsigned char missionType)
    {
        std::map<unsigned char, int>::const_iterator entry = counts.find(missionType);
        if (entry == counts.end())
            return 0;
        return entry->second;
    }
}

// FUN_06f49210 (06f49210-06f49261): player +0x5c map.
int CContentPlayerState::GetRandomMissionsCompleted(unsigned char missionType) const
{
    return FindMissionCount(m_Stats.m_RandomMissionsCompleted, missionType);
}

// FUN_06f49270 (06f49270-06f492c1): player +0x70 map.
int CContentPlayerState::GetRandomMissionsAborted(unsigned char missionType) const
{
    return FindMissionCount(m_Stats.m_RandomMissionsAborted, missionType);
}

// FUN_06f492d0 (06f492d0-06f49327): player +0x84 map.
int CContentPlayerState::GetRandomMissionsFailed(unsigned char missionType) const
{
    return FindMissionCount(m_Stats.m_RandomMissionsFailed, missionType);
}

// FUN_06f49330: vector at +0xb0.
int CContentPlayerState::GetBasesVisitedCount() const
{
    return (int)m_Stats.m_BasesVisited.size();
}

// FUN_06f49350: vector at +0xc0.
int CContentPlayerState::GetHolesVisitedCount() const
{
    return (int)m_Stats.m_HolesVisited.size();
}

// FUN_06f49370: vector at +0xa0.
int CContentPlayerState::GetSystemsVisitedCount() const
{
    return (int)m_Stats.m_SystemsVisited.size();
}

// FUN_06f49390: +0x98.
int CContentPlayerState::GetTotalCashEarned() const
{
    return (int)m_Stats.m_TotalCashEarned;
}

// FUN_06f493a0: +0x9c.
int CContentPlayerState::GetTotalTimePlayed() const
{
    return (int)m_Stats.m_TotalTimePlayed;
}

// FUN_06f493b0: map at +0x48.
unsigned int CContentPlayerState::GetShipTypesKilledCount() const
{
    return (unsigned int)m_Stats.m_ShipTypesKilled.size();
}

// FUN_06f493c0 (06f493c0-06f49434).
void CContentPlayerState::CopyShipTypesKilled(unsigned int* out) const
{
    for (std::map<unsigned int, int>::const_iterator it = m_Stats.m_ShipTypesKilled.begin();
         it != m_Stats.m_ShipTypesKilled.end(); ++it)
    {
        out[0] = it->first;
        out[1] = (unsigned int)it->second;
        out += 2;
    }
}

// FUN_06f48d80 (06f48d80-06f48da7).
unsigned int CContentPlayerState::FindRumor(unsigned int id) const
{
    for (std::vector<RumorRecord>::const_iterator it = m_Rumors.begin(); it != m_Rumors.end(); ++it)
    {
        if (it->rumorID == id)
            return it->count;
    }
    return 0;
}

// FUN_06f48db0 (06f48db0-06f48fa5, RET 4).
void CContentPlayerState::AddRumor(unsigned int id)
{
    for (std::vector<RumorRecord>::iterator it = m_Rumors.begin(); it != m_Rumors.end(); ++it)
    {
        if (it->rumorID == id)
        {
            ++it->count;
            return;
        }
    }
    RumorRecord record;
    record.rumorID = id;
    record.count = 1;
    m_Rumors.push_back(record);
}

// FUN_06f48ca0 (06f48ca0-06f48d7c, RET 8). Both searches compare BaseId and NpcId
// (the first through FUN_06f50140), so they find the same record.
void CContentPlayerState::RecordVnpcTalk(unsigned int baseID, unsigned int npcID)
{
    if (npcID == 0)
        return;
    std::vector<VnpcRecord>::iterator it = m_Vnpcs.begin();
    for (; it != m_Vnpcs.end(); ++it)
    {
        if (it->baseID == baseID && it->npcID == npcID)
            break;
    }
    if (it == m_Vnpcs.end() || it->talkCount == 0)
    {
        VnpcRecord record;
        record.baseID = baseID;
        record.npcID = npcID;
        record.talkCount = 1;
        record.missionState = VNPC_MISSION_NONE;
        m_Vnpcs.push_back(record);
        return;
    }
    if (it->missionState != VNPC_MISSION_ACTIVE)
        it->missionState = VNPC_MISSION_NONE;
    ++it->talkCount;
}

// FUN_06f48c50 (06f48c50-06f48c5f).
unsigned int CContentPlayerState::AllocateVendorOfferID()
{
    unsigned int const id = m_NextVendorOfferID;
    m_NextVendorOfferID = id + 1;
    return id;
}

// FUN_06f48070 (06f48070-06f480bb). The cash local is not initialised in retail
// (pub::Player::InspectCash writes it first on every path); the asset value starts at 0.0.
// The sum stays on the FPU (double).
double CContentPlayerState::GetWorth() const
{
    int cash = 0;
    pub::Player::InspectCash(m_PlayerID, cash);
    float assetValue = 0.0f;
    pub::Player::GetAssetValue(m_PlayerID, assetValue);
    return (double)cash + (double)assetValue;
}

// FUN_06f487d0 (06f487d0-06f488ab). A member without a state is skipped.
unsigned int CContentPlayerState::GetGroupLiveMission() const
{
    if (m_LiveMissionID != 0)
        return m_LiveMissionID;
    std::vector<unsigned int> members;
    pub::Player::GetGroupMembers(m_PlayerID, members);
    for (std::vector<unsigned int>::const_iterator it = members.begin(); it != members.end(); ++it)
    {
        CContentPlayerState* member = FindContentPlayerState(*it);
        if (member != nullptr && member->m_LiveMissionID != 0)
            return member->m_LiveMissionID;
    }
    return 0;
}

// FUN_06f495f0 (06f495f0-06f49777).
void ContentPlayerStats::Save(FILE* file) const
{
    for (std::map<unsigned int, int>::const_iterator it = m_ShipTypesKilled.begin();
         it != m_ShipTypesKilled.end(); ++it)
        fprintf(file, "ship_type_killed = %u, %d\n", it->first, it->second);

    for (std::map<unsigned char, int>::const_iterator it = m_RandomMissionsCompleted.begin();
         it != m_RandomMissionsCompleted.end(); ++it)
        fprintf(file, "rm_completed = %u, %d\n", (unsigned int)it->first, it->second);

    for (std::map<unsigned char, int>::const_iterator it = m_RandomMissionsAborted.begin();
         it != m_RandomMissionsAborted.end(); ++it)
        fprintf(file, "rm_aborted = %u, %d\n", (unsigned int)it->first, it->second);

    for (std::map<unsigned char, int>::const_iterator it = m_RandomMissionsFailed.begin();
         it != m_RandomMissionsFailed.end(); ++it)
        fprintf(file, "rm_failed = %u, %d\n", (unsigned int)it->first, it->second);

    fprintf(file, "total_cash_earned = %f\n", (double)m_TotalCashEarned);
    fprintf(file, "total_time_played = %f\n", (double)m_TotalTimePlayed);

    for (int index = 0; index < (int)m_SystemsVisited.size(); ++index)
        fprintf(file, "sys_visited = %u\n", m_SystemsVisited[index]);
    for (int index = 0; index < (int)m_BasesVisited.size(); ++index)
        fprintf(file, "base_visited = %u\n", m_BasesVisited[index]);
    for (int index = 0; index < (int)m_HolesVisited.size(); ++index)
        fprintf(file, "holes_visited = %u\n", m_HolesVisited[index]);
}

// FUN_06f49b00 (06f49b00-06f49b43).
CContentPlayerState* FindContentPlayerState(unsigned int playerID)
{
    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator entry =
        g_ContentPlayerStates.lower_bound(playerID);
    if (entry == g_ContentPlayerStates.end() || playerID < entry->first)
        return nullptr;
    return entry->second.get();
}

// FUN_06f47ba0 (06f47ba0-06f47d06, RET 8).
void CContentPlayerState::SetDockAccess(unsigned char can, std::vector<unsigned int> const* exceptions)
{
    m_CanDock = can;
    m_DockExceptions.clear();
    if (exceptions == nullptr || exceptions->empty() || exceptions == &m_DockExceptions)
        return;
    m_DockExceptions = *exceptions;
}

// FUN_06f47d60 (06f47d60-06f47ed1, RET 8).
void CContentPlayerState::SetTradelaneAccess(unsigned char can,
                                             std::vector<TlrException> const* exceptions)
{
    m_CanTradelane = can;
    m_TradelaneExceptions.clear();
    if (exceptions == nullptr || exceptions->empty() || exceptions == &m_TradelaneExceptions)
        return;
    m_TradelaneExceptions = *exceptions;
}

// FUN_06f47ee0 (06f47ee0-06f4800f, RET 8). The default is !can_tl. With a system record and
// a non-empty exception list, the lane of RingA is read (FUN_06f77bd0, result not tested).
// For every ring of that lane and every exception pair whose first ring is both that
// ring and RingA: RingB being either end of the pair, or a ring of the lane reached while the
// toggle (flipped at both pair ends, in lane order) is set, gives can_tl ? 1 : 0; a full scan
// without such a hit gives 2. The last pair processed decides.
int CContentPlayerState::CheckTradelaneRoute(unsigned int ringA, unsigned int ringB)
{
    int result = m_CanTradelane == 0 ? 1 : 0;
    if (m_SystemRecord == nullptr || m_TradelaneExceptions.empty())
        return result;

    std::vector<TradeLaneRing> rings;
    m_SystemRecord->GetTradeLaneRingsByRing(&ringA, &rings);
    for (std::vector<TradeLaneRing>::const_iterator lane = rings.begin(); lane != rings.end(); ++lane)
    {
        for (std::vector<TlrException>::const_iterator pair = m_TradelaneExceptions.begin();
             pair != m_TradelaneExceptions.end(); ++pair)
        {
            if (lane->m_ObjectID != pair->firstRingID || ringA != pair->firstRingID)
                continue;
            if (ringB == pair->firstRingID || ringB == pair->secondRingID)
            {
                result = m_CanTradelane != 0 ? 1 : 0;
                continue;
            }
            bool inside = false;
            bool hit = false;
            for (std::vector<TradeLaneRing>::const_iterator ring = rings.begin(); ring != rings.end(); ++ring)
            {
                if (ring->m_ObjectID == pair->firstRingID || ring->m_ObjectID == pair->secondRingID)
                    inside = !inside;
                if (ring->m_ObjectID == ringB && inside)
                {
                    hit = true;
                    break;
                }
            }
            result = hit ? (m_CanTradelane != 0 ? 1 : 0) : 2;
        }
    }
    return result;
}

// FUN_06f49c30 (06f49c30-06f49c42).
CContentPlayerState* GetFirstContentPlayerState()
{
    if (g_ContentPlayerStates.empty())
        return nullptr;
    return g_ContentPlayerStates.begin()->second.get();
}

// FUN_06f49bc0 (06f49bc0-06f49c25).
CContentPlayerState* FindContentPlayerStateByShip(unsigned int const* shipID)
{
    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it =
             g_ContentPlayerStates.begin();
         it != g_ContentPlayerStates.end(); ++it)
    {
        CContentPlayerShip* ship = it->second->m_ShipObject;
        if (ship != nullptr && ship->m_SpaceObjID == *shipID)
            return it->second.get();
    }
    return nullptr;
}

// FUN_06f49b50 (06f49b50-06f49bb1). No null check on the value.
CContentPlayerState* FindContentPlayerStateByLiveMission(unsigned int const* controllerID)
{
    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it =
             g_ContentPlayerStates.begin();
         it != g_ContentPlayerStates.end(); ++it)
    {
        if (it->second->m_LiveMissionID == *controllerID)
            return it->second.get();
    }
    return nullptr;
}

std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& GetContentPlayerStates()
{
    return g_ContentPlayerStates;
}

// FUN_06f47d10 (06f47d10-06f47d59, RET 4).
bool CContentPlayerState::CanDockAt(unsigned int dockTargetID) const
{
    bool listed = false;
    for (int index = 0; index < (int)m_DockExceptions.size(); ++index)
    {
        if (m_DockExceptions[index] == dockTargetID)
        {
            listed = true;
            break;
        }
    }
    if (m_CanDock != 0)
        return !listed;
    return listed;
}

// FUN_06f002e0 (06f002e0-06f003d6) lookup/erase/new/insert part.
CContentPlayerState* ReplaceContentPlayerState(unsigned int playerID)
{
    // On a hit the old state is deleted first, then the node is unlinked.
    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator entry =
        g_ContentPlayerStates.lower_bound(playerID);
    if (entry != g_ContentPlayerStates.end() && !(playerID < entry->first))
    {
        entry->second.reset();
        g_ContentPlayerStates.erase(entry);
    }
    std::unique_ptr<CContentPlayerState> state(new CContentPlayerState(playerID));
    std::pair<std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator, bool> inserted =
        g_ContentPlayerStates.emplace(playerID, std::move(state));
    return inserted.first->second.get();
}

// GameSupport message 8 (inlined there in retail).
void RemoveContentPlayerState(unsigned int playerID)
{
    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator entry =
        g_ContentPlayerStates.lower_bound(playerID);
    if (entry == g_ContentPlayerStates.end() || playerID < entry->first)
        return;
    // The state is deleted first, then the node is unlinked.
    entry->second.reset();
    g_ContentPlayerStates.erase(entry);
}

// FUN_06f48030 (06f48030-06f4804b, RET 4): the result of AdjustCash is dropped.
void CContentPlayerState::AdjustCash(int amount)
{
    unsigned int const id = m_PlayerID;
    pub::Player::AdjustCash(id, amount);
}

// FUN_06f48050 (06f48050-06f48062, RET 4).
void CContentPlayerState::RewardGroup(int amount)
{
    pub::Player::RewardGroup(m_PlayerID, amount);
}

// FUN_06f480c0 (06f480c0-06f480df): the size local starts at 1; GetGroupSize's result code is
// ignored.
unsigned int CContentPlayerState::GetGroupSize() const
{
    unsigned int size = 1;
    pub::Player::GetGroupSize(m_PlayerID, size);
    return size;
}

// FUN_06f487c0.
unsigned int CContentPlayerState::GetLiveMission() const
{
    return m_LiveMissionID;
}

namespace
{
    // FUN_06f48a20's leave-mission step for one state (inlined twice: per group member and
    // for the player alone).
    void LeaveLiveMission(CContentPlayerState* state)
    {
        state->m_LiveMissionID = 0;
        unsigned int const message[2] = {0, state->m_PlayerID};
        unsigned int const noController = 0;
        pub::Controller::_SendMessage(noController, pub::Controller::Message::PLAYER_MISSION_CHANGED, message);
        pub::Player::SetMsnID(state->m_PlayerID, state->m_LiveMissionID, state->m_PlayerID, false, 0);
    }
}

// FUN_06f48a20 (06f48a20-06f48b93, RET 0xc). The first argument is never read.
void CContentPlayerState::EndLiveMission(unsigned int unused, int vnpcState, bool group)
{
    (void)unused;
    for (int index = 0; index < (int)m_Vnpcs.size(); ++index)
    {
        if (m_Vnpcs[index].missionState == VNPC_MISSION_ACTIVE)
            m_Vnpcs[index].missionState = (unsigned int)vnpcState;
    }
    if (!group)
    {
        LeaveLiveMission(this);
        return;
    }
    // Every group member with a state, in member order.
    std::vector<unsigned int> members;
    pub::Player::GetGroupMembers(m_PlayerID, members);
    for (int index = 0; index < (int)members.size(); ++index)
    {
        CContentPlayerState* member = FindContentPlayerState(members[index]);
        if (member == nullptr)
            continue;
        LeaveLiveMission(member);
    }
}

// GameSupport message 0x20 (heartbeat).
void UpdateAllContentPlayerTimes(float deltaTime)
{
    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it =
             g_ContentPlayerStates.begin();
         it != g_ContentPlayerStates.end(); ++it)
        it->second->UpdateTime(deltaTime);
}

// ---- Random-mission support (TU47 mission object) ----

// FUN_06f471a0 (06f471a0-06f471a6).
unsigned int CContentPlayerState::GetFlags() const
{
    return m_EncounterFlags;
}

// FUN_06f471b0 (06f471b0-06f471ba, RET 4).
void CContentPlayerState::SetFlags(unsigned int flags)
{
    m_EncounterFlags = flags;
}

// FUN_06f471c0 (06f471c0-06f471ca, RET 4).
void CContentPlayerState::SetCountdown(float countdown)
{
    m_MissionAreaTimeout = countdown;
}

// FUN_06f480e0 (06f480e0-06f4818d, RET 4): the name goes into a local first (GetName's result
// code is ignored), then *Out is built from it.
std::wstring* CContentPlayerState::GetName(std::wstring* out) const
{
    std::wstring name;
    pub::Player::GetName(m_PlayerID, name);
    *out = name;
    return out;
}

// FUN_06f48190 (06f48190-06f481bc, RET 4): the local answer starts false; the call's result
// code is ignored.
bool CContentPlayerState::IsGroupMember(unsigned int otherPlayerID) const
{
    bool member = false;
    if (m_PlayerID == otherPlayerID)
        return true;
    pub::Player::IsGroupMember(m_PlayerID, otherPlayerID, member);
    return member;
}

// FUN_06f481c0 (06f481c0-06f481d2, RET 4).
void CContentPlayerState::GetGroupMembers(std::vector<unsigned int>* out) const
{
    pub::Player::GetGroupMembers(m_PlayerID, *out);
}

// FUN_06f48ba0 (06f48ba0-06f48c0a, RET 0x10). The message goes to controller 0 (the zeroed
// ControllerId argument slot is reused as the const uint& target).
void CContentPlayerState::JoinMission(unsigned int const* controllerID, unsigned int subID,
                                      bool notify, unsigned int notifyArg)
{
    m_LiveMissionID = *controllerID;
    unsigned int const message[2] = {*controllerID, m_PlayerID};
    unsigned int const noController = 0;
    pub::Controller::_SendMessage(noController, pub::Controller::Message::PLAYER_MISSION_CHANGED, message);
    if (subID == 0)
        subID = m_PlayerID;
    pub::Player::SetMsnID(m_PlayerID, m_LiveMissionID, subID, notify, notifyArg);
}

// FUN_06f49090 (06f49090-06f49100, RET 4).
void CContentPlayerState::CountRandomMissionCompleted(unsigned char missionType)
{
    std::map<unsigned char, int>::iterator entry = m_Stats.m_RandomMissionsCompleted.find(missionType);
    if (entry == m_Stats.m_RandomMissionsCompleted.end())
        m_Stats.m_RandomMissionsCompleted.insert(std::pair<unsigned char const, int>(missionType, 1));
    else
        ++entry->second;
}

// FUN_06f49110 (06f49110-06f49180, RET 4): the same on +0x70.
void CContentPlayerState::CountRandomMissionAborted(unsigned char missionType)
{
    std::map<unsigned char, int>::iterator entry = m_Stats.m_RandomMissionsAborted.find(missionType);
    if (entry == m_Stats.m_RandomMissionsAborted.end())
        m_Stats.m_RandomMissionsAborted.insert(std::pair<unsigned char const, int>(missionType, 1));
    else
        ++entry->second;
}

// FUN_06f49190 (06f49190-06f49206, RET 4): the same on +0x84.
void CContentPlayerState::CountRandomMissionFailed(unsigned char missionType)
{
    std::map<unsigned char, int>::iterator entry = m_Stats.m_RandomMissionsFailed.find(missionType);
    if (entry == m_Stats.m_RandomMissionsFailed.end())
        m_Stats.m_RandomMissionsFailed.insert(std::pair<unsigned char const, int>(missionType, 1));
    else
        ++entry->second;
}

// FUN_06f488b0 (06f488b0-06f48a12, RET 0x14). VnpcOwner is only the vnpc key.
// Deviation: retail writes the vnpc flag at the found record or, when none matches, at +0xc
// of end() (past the vector); the port writes only a found record.
void CContentPlayerState::JoinMissionAsGroup(unsigned int controllerID, unsigned int vnpcOwner,
                                             IDString const* vnpc, bool notify,
                                             unsigned int notifyArg)
{
    if (vnpcOwner != 0 && !vnpc->IsEmpty())
    {
        for (std::vector<VnpcRecord>::iterator it = m_Vnpcs.begin(); it != m_Vnpcs.end(); ++it)
        {
            if (it->baseID == vnpcOwner && it->npcID == vnpc->m_ID)
            {
                it->missionState = VNPC_MISSION_ACTIVE;
                break;
            }
        }
    }

    std::vector<unsigned int> members;
    pub::Player::GetGroupMembers(m_PlayerID, members);
    for (std::vector<unsigned int>::iterator it = members.begin(); it != members.end(); ++it)
    {
        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator entry =
            g_ContentPlayerStates.find(*it);
        if (entry == g_ContentPlayerStates.end() || entry->second == nullptr)
            continue;
        CContentPlayerState* member = entry->second.get();
        member->m_LiveMissionID = controllerID;
        unsigned int const message[2] = {controllerID, member->m_PlayerID};
        unsigned int const noController = 0;
        pub::Controller::_SendMessage(noController, pub::Controller::Message::PLAYER_MISSION_CHANGED, message);
        unsigned int subID = m_PlayerID;
        if (subID == 0)
            subID = member->m_PlayerID;
        pub::Player::SetMsnID(member->m_PlayerID, member->m_LiveMissionID, subID, notify, notifyArg);
    }
}

// FUN_06f48770 (06f48770-06f487b6, RET 0xc).
bool CContentPlayerState::FindVnpcMissionState(unsigned int baseID, unsigned int const* npcID,
                                         unsigned int* outValue) const
{
    for (std::vector<VnpcRecord>::const_iterator it = m_Vnpcs.begin(); it != m_Vnpcs.end(); ++it)
    {
        if (it->baseID == baseID && it->npcID == *npcID)
        {
            *outValue = it->missionState;
            return true;
        }
    }
    return false;
}

// FUN_06f48c60 (06f48c60-06f48c9d, RET 8).
unsigned int CContentPlayerState::GetVnpcTalkCount(unsigned int baseID, unsigned int npcID) const
{
    for (std::vector<VnpcRecord>::const_iterator it = m_Vnpcs.begin(); it != m_Vnpcs.end(); ++it)
    {
        if (it->baseID == baseID && it->npcID == npcID)
            return it->talkCount;
    }
    return 0;
}

// FUN_06f48c20 (06f48c20-06f48c2a, RET 4).
void CContentPlayerState::SetManeuverBehaviorID(unsigned int value)
{
    m_ManeuverBehaviorID = value;
}

// FUN_06f48c40 (06f48c40-06f48c4a, RET 4).
void CContentPlayerState::SetManeuverTargetID(unsigned int value)
{
    m_ManeuverTargetID = value;
}

// FUN_06f48c10 (06f48c10-06f48c16).
unsigned int CContentPlayerState::GetManeuverBehaviorID() const
{
    return m_ManeuverBehaviorID;
}

// FUN_06f48c30 (06f48c30-06f48c36).
unsigned int CContentPlayerState::GetManeuverTargetID() const
{
    return m_ManeuverTargetID;
}

// FUN_06f48fb0 (06f48fb0-06f49020, RET 4).
void CContentPlayerState::CountShipTypeKilled(unsigned int shipArchID)
{
    std::map<unsigned int, int>::iterator entry = m_Stats.m_ShipTypesKilled.find(shipArchID);
    if (entry == m_Stats.m_ShipTypesKilled.end())
        m_Stats.m_ShipTypesKilled.insert(std::pair<unsigned int const, int>(shipArchID, 1));
    else
        ++entry->second;
}

// FUN_06f49f90 (06f49f90-06f49fc6): the player vector is m_SystemInfo +0xb8 (FUN_06f78ee0).
bool IsContentSystemOccupied(unsigned int systemID)
{
    CSystemInfo* system = FindSystemInfo(&systemID);
    return !system->m_Players.empty();
}

// FUN_06f47850 (06f47850-06f4786a).
void CContentPlayerShip::ResetHostileState()
{
    m_InCombat = 0;
    m_CalmSince = (double)(-1.0f);                                   // DAT_06fb7d70
    m_HostileContactCount = 0;
}

// FUN_06f47840 (06f47840-06f47846).
double CContentPlayerShip::GetCalmSince() const
{
    return m_CalmSince;
}

// FUN_06f47870 (06f47870-06f47876).
int CContentPlayerShip::GetHostileContactCount() const
{
    return m_HostileContactCount;
}

// FUN_06f47590 (06f47590-06f4782f, RET 4). The ship's system (+0xdc) is not null-tested.
// The squared distance y*y + z*z + x*x (x87; double here) is compared with 2500^2
// (DAT_06fbafd0); unordered skips. A listed contact is refreshed -- in single player only
// while the object's attitude towards the ship is not above -0.6 (DAT_06fbafc0); an unlisted
// object with attitude <= -0.6 is appended and counted. Contacts not seen this pass are
// erased. Leaving combat sets m_CalmSince to the game time and unmutes the system's NPC ships
// (FUN_06f73bb0(1)); entering it sets m_CalmSince = -1.0 and mutes them (FUN_06f73bb0(0)).
void CContentPlayerShip::UpdateHostileContacts(float deltaTime)
{
    for (std::list<HostileContact>::iterator it = m_HostileContacts.begin();
         it != m_HostileContacts.end(); ++it)
    {
        it->timeSinceSeen = it->timeSinceSeen + deltaTime;
    }

    CSystemInfo* shipSystem = GetSystem();                                    // FUN_06eea860
    Vector position;
    GetPosition(&position);                                                   // FUN_06eb70f0
    for (std::list<CContentSpaceObj*>::iterator objIt = shipSystem->m_SpaceObjs.begin();
         objIt != shipSystem->m_SpaceObjs.end(); ++objIt)
    {
        CContentSpaceObj* object = *objIt;
        Vector objectPosition;
        object->GetPosition(&objectPosition);
        Vector const delta = SubtractVectors(objectPosition, position);
        double distanceSquare = (double)delta.y * delta.y +
                                (double)delta.z * delta.z +
                                (double)delta.x * delta.x;
        if (!(distanceSquare <= 6250000.0f))
            continue;

        std::list<HostileContact>::iterator contact = m_HostileContacts.begin();
        for (; contact != m_HostileContacts.end(); ++contact)
        {
            if (contact->object == object)
                break;
        }

        if (contact != m_HostileContacts.end())
        {
            if (pub::SinglePlayer())
            {
                int shipRep = m_ReputationHandle->GetReputation();
                int objectRep = object->m_ReputationHandle->GetReputation();
                float attitude = 0.0f;
                pub::Reputation::GetAttitude(objectRep, shipRep, attitude);
                if (attitude > -0.6f)
                    continue;
            }
            contact->timeNear = deltaTime + contact->timeNear;
            contact->timeSinceSeen = 0.0f;
            continue;
        }

        int shipRep = m_ReputationHandle->GetReputation();
        int objectRep = object->m_ReputationHandle->GetReputation();
        float attitude = 0.0f;
        pub::Reputation::GetAttitude(objectRep, shipRep, attitude);
        if (!(attitude <= -0.6f))
            continue;
        HostileContact newContact;
        newContact.object = object;
        newContact.timeNear = deltaTime;
        newContact.timeSinceSeen = 0.0f;
        m_HostileContacts.push_back(newContact);                                // FUN_06eaed40
        ++m_HostileContactCount;
    }

    std::list<HostileContact>::iterator it = m_HostileContacts.begin();
    while (it != m_HostileContacts.end())
    {
        if (it->timeSinceSeen == 0.0f)
            ++it;
        else
            it = m_HostileContacts.erase(it);
    }

    if (m_HostileContacts.empty())
    {
        if (m_InCombat == 0)
            return;
        m_InCombat = 0;
        m_CalmSince = GetContentGameTime();                                     // FUN_06efec10
        m_HostileContactCount = 0;
        CSystemInfo* calmSystem = GetSystem();
        if (calmSystem != nullptr)
            calmSystem->SetNpcShipsCommEnabled(true);                            // FUN_06f73bb0
        return;
    }

    if (m_InCombat != 0)
        return;
    m_InCombat = 1;
    m_CalmSince = (double)(-1.0f);
    CSystemInfo* hostileSystem = GetSystem();
    if (hostileSystem != nullptr)
        hostileSystem->SetNpcShipsCommEnabled(false);                            // FUN_06f73bb0
}
