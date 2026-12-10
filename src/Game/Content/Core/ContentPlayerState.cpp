// Per-player content state: construction, the player ship, location tracking, save, rumors,
// vnpc records and the dock and tradelane access checks. See ContentPlayerState.h.
//
// Load, statistics and rank are in ContentPlayerStateLoad.cpp.
//
// Retail: Content.dll.

// Included first so that its static ids are initialized before the player-state map.
#include "StaticIDs.h"

#include "ContentPlayerState.h"
#include "SpaceSupport/GateLocks.h"
#include "Bases/BaseDB.h"
#include "ContentInternal.h"
#include "IDLists.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/IServerTypes.h"

#include <algorithm>
#include <memory>

// Types and helpers local to this file.
namespace
{
    // The player states by player id. As in the original, the destructor only frees the
    // nodes: a state still in the map at unload is never deleted. Logout
    // (Message::PLAYER_LOGOUT) and CGameSupport::OnPlayerLoad are the only places that delete
    // a state.
    struct ContentPlayerStateMap : public std::map<unsigned int, std::unique_ptr<CContentPlayerState>>
    {
        ~ContentPlayerStateMap()
        {
            for (iterator it = begin(); it != end(); ++it)
                it->second.release();
        }
    };

    ContentPlayerStateMap g_ContentPlayerStates;

    // The id of "FP7_system", looked up again by OnSystemChange on every call.
    unsigned int g_Fp7SystemID = 0;
} // namespace

// Retail: 0x06eb6be0
CContentPlayerStateBase::CContentPlayerStateBase()
    : m_Reputation(-1)
{
}

// The original does not initialise the out value; the Server export always writes it
// (0xffffffff on failure).
// Retail: 0x06eb6bb0
unsigned int CContentPlayerStateBase::GetAffiliation() const
{
    int handle = m_Reputation;
    unsigned int affiliation;
    pub::Reputation::GetAffiliation(handle, affiliation);
    return affiliation;
}

// Retail: 0x06f33f80
int CContentPlayerStateBase::GetReputation() const
{
    return m_Reputation;
}

// Never deletes: the map owns the object.
// Retail: 0x06f479a0
unsigned int CContentPlayerState::Release()
{
    --m_ReferenceCount;
    return m_ReferenceCount;
}

// Retail: 0x06f46b90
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

// Retail: 0x06f471d0
CContentPlayerShip::CContentPlayerShip(CContentPlayerShipParams const* params)
    : CContentShipBase(params)
{
    SpaceObjID = params->ShipID;

    // CSetPersonalityParams with only the state graph set.
    pub::AI::CSetPersonalityParams op;
    op.SetPersonality = 0;
    op.StateGraphID = pub::StateGraph::GetStateGraph("PLAYER", pub::StateGraph::LEADER);
    op.ContentCallbackObject = nullptr;
    op.DirectiveCallbackObject = nullptr;
    pub::AI::SubmitState(SpaceObjID, &op);
}

// Member and base destructors only.
// Retail: 0x06f472e0
CContentPlayerShip::~CContentPlayerShip()
{
}

// Retail: 0x06f47430
void CContentPlayerShip::OnTargetChanged(unsigned int const* newTargetID)
{
    m_TargetID = *newTargetID;
    unsigned int type;
    pub::SpaceObj::GetType(*newTargetID, type);

    CContentPlayerState* owner = FindContentPlayerStateByShip(&SpaceObjID);
    if (owner == nullptr || (type & OBJ_JUMP_HOLE) == 0)
        return;

    // The hole and its jump target, each once, into holes_visited.
    std::vector<unsigned int>& holes = owner->Stats.HolesVisited;
    unsigned int hole = *newTargetID;
    AppendUnique(&holes, hole);
    unsigned int jumpSystem = 0;
    unsigned int jumpObject = 0;
    pub::SpaceObj::GetJumpTarget(*newTargetID, jumpSystem, jumpObject);
    AppendUnique(&holes, jumpObject);
}

// Retail: 0x06f47880
void CContentPlayerState::SetShipObject(CContentPlayerShip* newShip)
{
    if (m_ShipObject != nullptr)
        delete m_ShipObject;
    m_ShipObject = newShip;
}

// Retail: 0x06f478c0
CSystemInfo* CContentPlayerState::GetSystemRecord() const
{
    return m_SystemRecord;
}

// Retail: 0x06f47980
CContentBase* CContentPlayerState::GetBaseRecord() const
{
    return m_BaseRecord;
}

// Retail: 0x06f478b0
unsigned int CContentPlayerState::GetSystemID() const
{
    if (m_SystemRecord == nullptr)
        return 0;
    return m_SystemRecord->GetSystemID();
}

// Retail: 0x06f481e0
unsigned int CContentPlayerState::GetShipID() const
{
    if (m_ShipObject == nullptr)
        return 0;
    return m_ShipObject->SpaceObjID;
}

// Retail: 0x06ef00d0
bool CContentPlayerState::HasShip() const
{
    return m_ShipObject != nullptr;
}

// The GetBasePosition result is ignored.
// Retail: 0x06f47af0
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
        unsigned int const baseID = m_BaseRecord != nullptr ? m_BaseRecord->BaseID : 0;
        unsigned int const systemID = m_SystemRecord != nullptr ? m_SystemRecord->GetSystemID() : 0;
        pub::GF::GetBasePosition(systemID, baseID, position);
    }
    *out = position;
    return out;
}

// Retail: 0x06f478d0
void CContentPlayerState::OnSystemChange(unsigned int systemID)
{
    m_SystemRecord = FindSystemInfo(&systemID);
    if (m_ShipObject != nullptr)
    {
        m_ShipObject->SetSystem(m_SystemRecord);
    }

    if ((systemID & ID_VALUE_MASK) == 0)
        return;

    pub::GetSystemID(g_Fp7SystemID, "FP7_system");
    if (systemID == g_Fp7SystemID)
        return;

    AppendUnique(&Stats.SystemsVisited, systemID);
}

// Retail: 0x06f479b0
void CContentPlayerState::OnBaseChange(unsigned int baseID)
{
    m_BaseRecord = FindContentBaseInfo(&baseID);
    if ((baseID & ID_VALUE_MASK) == 0)
        return;

    AppendUnique(&Stats.BasesVisited, baseID);
}

// Retail: 0x06f47b90
void CContentPlayerState::SetLocation(unsigned int inLocationID)
{
    m_LocationID = inLocationID;
}

// Retail: 0x06f49030
void CContentPlayerState::UpdateTime(float deltaTime)
{
    Stats.TotalTimePlayed = deltaTime + Stats.TotalTimePlayed;

    // -1.0f means idle; NaN goes on.
    if (m_MissionAreaTimeout == -1.0f)
        return;

    // Greater (or unordered) keeps counting; less or equal resets the countdown and
    // PLAYER_FLAG_MISSION_AREA.
    m_MissionAreaTimeout = m_MissionAreaTimeout - deltaTime;
    if (m_MissionAreaTimeout <= 0.0f)
    {
        m_MissionAreaTimeout = -1.0f;
        m_EncounterFlags &= ~(unsigned int)PLAYER_FLAG_MISSION_AREA;
    }
}

// Retail: 0x06f481f0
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
        // As in the original, the buffer is printed uninitialized when the lookup misses.
        char baseNickname[0x40];
        pub::GetBaseNickname(baseNickname, 0x40, record.BaseID);
        IDString vnpcID;
        vnpcID.ID = record.NpcID;
        fprintf(file, "%s = %u, %u, %u, %u ; %s, %s\n", "vnpc", record.BaseID,
                record.NpcID, record.TalkCount, record.MissionState, baseNickname,
                vnpcID.GetString());
    }

    for (int index = 0; index < (int)m_Rumors.size(); ++index)
        fprintf(file, "%s = %u, %u\n", "rumor", m_Rumors[index].RumorID, m_Rumors[index].Count);

    fprintf(file, "%s = %d\n", "can_dock", m_CanDock != 0 ? 1 : 0);
    for (int index = 0; index < (int)m_DockExceptions.size(); ++index)
        fprintf(file, "%s = %u\n", "dock_exception", m_DockExceptions[index]);

    fprintf(file, "%s = %d\n", "can_tl", m_CanTradelane != 0 ? 1 : 0);
    for (int index = 0; index < (int)m_TradelaneExceptions.size(); ++index)
    {
        fprintf(file, "%s = %u, %u\n", "tlr_exception", m_TradelaneExceptions[index].FirstRingID,
                m_TradelaneExceptions[index].SecondRingID);
    }

    Stats.Save(file);
}

// Helpers local to this file.
namespace
{
    // The count of one random-mission type, or 0.
    int FindMissionCount(std::map<unsigned char, int> const& counts, unsigned char missionType)
    {
        std::map<unsigned char, int>::const_iterator entry = counts.find(missionType);
        if (entry == counts.end())
            return 0;
        return entry->second;
    }
} // namespace

// Retail: 0x06f49210
int CContentPlayerState::GetRandomMissionsCompleted(unsigned char missionType) const
{
    return FindMissionCount(Stats.RandomMissionsCompleted, missionType);
}

// Retail: 0x06f49270
int CContentPlayerState::GetRandomMissionsAborted(unsigned char missionType) const
{
    return FindMissionCount(Stats.RandomMissionsAborted, missionType);
}

// Retail: 0x06f492d0
int CContentPlayerState::GetRandomMissionsFailed(unsigned char missionType) const
{
    return FindMissionCount(Stats.RandomMissionsFailed, missionType);
}

// Retail: 0x06f49330
int CContentPlayerState::GetBasesVisitedCount() const
{
    return (int)Stats.BasesVisited.size();
}

// Retail: 0x06f49350
int CContentPlayerState::GetHolesVisitedCount() const
{
    return (int)Stats.HolesVisited.size();
}

// Retail: 0x06f49370
int CContentPlayerState::GetSystemsVisitedCount() const
{
    return (int)Stats.SystemsVisited.size();
}

// Retail: 0x06f49390
int CContentPlayerState::GetTotalCashEarned() const
{
    return (int)Stats.TotalCashEarned;
}

// Retail: 0x06f493a0
int CContentPlayerState::GetTotalTimePlayed() const
{
    return (int)Stats.TotalTimePlayed;
}

// Retail: 0x06f493b0
unsigned int CContentPlayerState::GetShipTypesKilledCount() const
{
    return (unsigned int)Stats.ShipTypesKilled.size();
}

// Retail: 0x06f493c0
void CContentPlayerState::CopyShipTypesKilled(PlayerStatsShipKills* out) const
{
    for (std::map<unsigned int, int>::const_iterator it = Stats.ShipTypesKilled.begin();
         it != Stats.ShipTypesKilled.end(); ++it, ++out)
    {
        out->ShipArchID = it->first;
        out->Count = it->second;
    }
}

// Retail: 0x06f48d80
unsigned int CContentPlayerState::FindRumor(unsigned int id) const
{
    for (std::vector<RumorRecord>::const_iterator it = m_Rumors.begin(); it != m_Rumors.end(); ++it)
    {
        if (it->RumorID == id)
            return it->Count;
    }
    return 0;
}

// Retail: 0x06f48db0
void CContentPlayerState::AddRumor(unsigned int id)
{
    for (std::vector<RumorRecord>::iterator it = m_Rumors.begin(); it != m_Rumors.end(); ++it)
    {
        if (it->RumorID == id)
        {
            ++it->Count;
            return;
        }
    }
    RumorRecord record;
    record.RumorID = id;
    record.Count = 1;
    m_Rumors.push_back(record);
}

// The original searches the records twice, both times comparing BaseID and NpcID; one search
// finds the same record.
// Retail: 0x06f48ca0
void CContentPlayerState::RecordVnpcTalk(unsigned int baseID, unsigned int npcID)
{
    if (npcID == 0)
        return;
    std::vector<VnpcRecord>::iterator it = m_Vnpcs.begin();
    for (; it != m_Vnpcs.end(); ++it)
    {
        if (it->BaseID == baseID && it->NpcID == npcID)
            break;
    }
    if (it == m_Vnpcs.end() || it->TalkCount == 0)
    {
        VnpcRecord record;
        record.BaseID = baseID;
        record.NpcID = npcID;
        record.TalkCount = 1;
        record.MissionState = VNPC_MISSION_NONE;
        m_Vnpcs.push_back(record);
        return;
    }
    if (it->MissionState != VNPC_MISSION_ACTIVE)
        it->MissionState = VNPC_MISSION_NONE;
    ++it->TalkCount;
}

// Retail: 0x06f48c50
unsigned int CContentPlayerState::AllocateVendorOfferID()
{
    unsigned int const id = m_NextVendorOfferID;
    m_NextVendorOfferID = id + 1;
    return id;
}

// The original leaves the cash local uninitialised (pub::Player::InspectCash writes it on
// every path); here it starts at 0. The asset value starts at 0.0. The sum is returned in
// double, as the x87 stack holds it.
// Retail: 0x06f48070
double CContentPlayerState::GetWorth() const
{
    int cash = 0;
    pub::Player::InspectCash(m_PlayerID, cash);
    float assetValue = 0.0f;
    pub::Player::GetAssetValue(m_PlayerID, assetValue);
    return (double)cash + (double)assetValue;
}

// A member without a state is skipped.
// Retail: 0x06f487d0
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

// Retail: 0x06f495f0
void ContentPlayerStats::Save(FILE* file) const
{
    for (std::map<unsigned int, int>::const_iterator it = ShipTypesKilled.begin();
         it != ShipTypesKilled.end(); ++it)
        fprintf(file, "ship_type_killed = %u, %d\n", it->first, it->second);

    for (std::map<unsigned char, int>::const_iterator it = RandomMissionsCompleted.begin();
         it != RandomMissionsCompleted.end(); ++it)
        fprintf(file, "rm_completed = %u, %d\n", (unsigned int)it->first, it->second);

    for (std::map<unsigned char, int>::const_iterator it = RandomMissionsAborted.begin();
         it != RandomMissionsAborted.end(); ++it)
        fprintf(file, "rm_aborted = %u, %d\n", (unsigned int)it->first, it->second);

    for (std::map<unsigned char, int>::const_iterator it = RandomMissionsFailed.begin();
         it != RandomMissionsFailed.end(); ++it)
        fprintf(file, "rm_failed = %u, %d\n", (unsigned int)it->first, it->second);

    fprintf(file, "total_cash_earned = %f\n", (double)TotalCashEarned);
    fprintf(file, "total_time_played = %f\n", (double)TotalTimePlayed);

    for (int index = 0; index < (int)SystemsVisited.size(); ++index)
        fprintf(file, "sys_visited = %u\n", SystemsVisited[index]);
    for (int index = 0; index < (int)BasesVisited.size(); ++index)
        fprintf(file, "base_visited = %u\n", BasesVisited[index]);
    for (int index = 0; index < (int)HolesVisited.size(); ++index)
        fprintf(file, "holes_visited = %u\n", HolesVisited[index]);
}

// Retail: 0x06f49b00
CContentPlayerState* FindContentPlayerState(unsigned int playerID)
{
    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator entry =
        g_ContentPlayerStates.lower_bound(playerID);
    if (entry == g_ContentPlayerStates.end() || playerID < entry->first)
        return nullptr;
    return entry->second.get();
}

// Retail: 0x06f47ba0
void CContentPlayerState::SetDockAccess(unsigned char can, std::vector<unsigned int> const* exceptions)
{
    m_CanDock = can;
    m_DockExceptions.clear();
    if (exceptions == nullptr || exceptions->empty() || exceptions == &m_DockExceptions)
        return;
    m_DockExceptions = *exceptions;
}

// Retail: 0x06f47d60
void CContentPlayerState::SetTradelaneAccess(unsigned char can,
                                             std::vector<TlrException> const* exceptions)
{
    m_CanTradelane = can;
    m_TradelaneExceptions.clear();
    if (exceptions == nullptr || exceptions->empty() || exceptions == &m_TradelaneExceptions)
        return;
    m_TradelaneExceptions = *exceptions;
}

// The default is !can_tl. With a system record and a non-empty exception list, the lane of
// ringA is read (GetTradeLaneRingsByRing, its result not tested). For every ring of that lane
// and every exception pair whose first ring is both that ring and ringA: ringB being either
// end of the pair, or a ring of the lane reached while the toggle (flipped at both pair ends,
// in lane order) is set, gives can_tl ? 1 : 0; a full scan without such a hit gives 2. The
// last pair processed decides.
// Retail: 0x06f47ee0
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
            if (lane->ObjectID != pair->FirstRingID || ringA != pair->FirstRingID)
                continue;
            if (ringB == pair->FirstRingID || ringB == pair->SecondRingID)
            {
                result = m_CanTradelane != 0 ? 1 : 0;
                continue;
            }
            bool inside = false;
            bool hit = false;
            for (std::vector<TradeLaneRing>::const_iterator ring = rings.begin(); ring != rings.end(); ++ring)
            {
                if (ring->ObjectID == pair->FirstRingID || ring->ObjectID == pair->SecondRingID)
                    inside = !inside;
                if (ring->ObjectID == ringB && inside)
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

// Retail: 0x06f49c30
CContentPlayerState* GetFirstContentPlayerState()
{
    if (g_ContentPlayerStates.empty())
        return nullptr;
    return g_ContentPlayerStates.begin()->second.get();
}

// Retail: 0x06f49bc0
CContentPlayerState* FindContentPlayerStateByShip(unsigned int const* shipID)
{
    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it =
             g_ContentPlayerStates.begin();
         it != g_ContentPlayerStates.end(); ++it)
    {
        CContentPlayerShip* ship = it->second->GetShipObject();
        if (ship != nullptr && ship->SpaceObjID == *shipID)
            return it->second.get();
    }
    return nullptr;
}

// No null check on the value.
// Retail: 0x06f49b50
CContentPlayerState* FindContentPlayerStateByLiveMission(unsigned int const* controllerID)
{
    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it =
             g_ContentPlayerStates.begin();
         it != g_ContentPlayerStates.end(); ++it)
    {
        if (it->second->GetLiveMission() == *controllerID)
            return it->second.get();
    }
    return nullptr;
}

std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& GetContentPlayerStates()
{
    return g_ContentPlayerStates;
}

// Retail: 0x06f47d10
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

// The lookup, erase, new and insert part of CGameSupport::OnPlayerLoad.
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

// GameSupport Message::PLAYER_LOGOUT (inline there in the original).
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

// The result of AdjustCash is dropped.
// Retail: 0x06f48030
void CContentPlayerState::AdjustCash(int amount)
{
    unsigned int const id = m_PlayerID;
    pub::Player::AdjustCash(id, amount);
}

// Retail: 0x06f48050
void CContentPlayerState::RewardGroup(int amount)
{
    pub::Player::RewardGroup(m_PlayerID, amount);
}

// The size local starts at 1; GetGroupSize's result code is ignored.
// Retail: 0x06f480c0
unsigned int CContentPlayerState::GetGroupSize() const
{
    unsigned int size = 1;
    pub::Player::GetGroupSize(m_PlayerID, size);
    return size;
}

// Retail: 0x06f487c0
unsigned int CContentPlayerState::GetLiveMission() const
{
    return m_LiveMissionID;
}

// EndLiveMission's leave-mission step for one state (inline twice in the original: per group
// member and for the player alone).
void CContentPlayerState::LeaveLiveMission()
{
    m_LiveMissionID = 0;
    pub::Controller::PlayerMissionChangedMessage const message = {0, m_PlayerID};
    unsigned int const noController = 0;
    pub::Controller::_SendMessage(noController, pub::Controller::Message::PLAYER_MISSION_CHANGED, &message);
    pub::Player::SetMsnID(m_PlayerID, m_LiveMissionID, m_PlayerID, false, 0);
}

// The first argument is never read.
// Retail: 0x06f48a20
void CContentPlayerState::EndLiveMission(unsigned int unused, int vnpcState, bool group)
{
    (void)unused;
    for (int index = 0; index < (int)m_Vnpcs.size(); ++index)
    {
        if (m_Vnpcs[index].MissionState == VNPC_MISSION_ACTIVE)
            m_Vnpcs[index].MissionState = (unsigned int)vnpcState;
    }
    if (!group)
    {
        LeaveLiveMission();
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
        member->LeaveLiveMission();
    }
}

// GameSupport Message::HEARTBEAT.
void UpdateAllContentPlayerTimes(float deltaTime)
{
    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it =
             g_ContentPlayerStates.begin();
         it != g_ContentPlayerStates.end(); ++it)
        it->second->UpdateTime(deltaTime);
}

// ---- Random-mission support ----

// Retail: 0x06f471a0
unsigned int CContentPlayerState::GetFlags() const
{
    return m_EncounterFlags;
}

// Retail: 0x06f471b0
void CContentPlayerState::SetFlags(unsigned int flags)
{
    m_EncounterFlags = flags;
}

// Retail: 0x06f471c0
void CContentPlayerState::SetCountdown(float countdown)
{
    m_MissionAreaTimeout = countdown;
}

// The name goes into a local first (GetName's result code is ignored), then *out is built
// from it.
// Retail: 0x06f480e0
std::wstring* CContentPlayerState::GetName(std::wstring* out) const
{
    std::wstring name;
    pub::Player::GetName(m_PlayerID, name);
    *out = name;
    return out;
}

// The local answer starts false; the call's result code is ignored.
// Retail: 0x06f48190
bool CContentPlayerState::IsGroupMember(unsigned int otherPlayerID) const
{
    bool member = false;
    if (m_PlayerID == otherPlayerID)
        return true;
    pub::Player::IsGroupMember(m_PlayerID, otherPlayerID, member);
    return member;
}

// Retail: 0x06f481c0
void CContentPlayerState::GetGroupMembers(std::vector<unsigned int>* out) const
{
    pub::Player::GetGroupMembers(m_PlayerID, *out);
}

// The message goes to controller 0.
// Retail: 0x06f48ba0
void CContentPlayerState::JoinMission(unsigned int const* controllerID, unsigned int subID,
                                      bool notify, unsigned int notifyArg)
{
    m_LiveMissionID = *controllerID;
    pub::Controller::PlayerMissionChangedMessage const message = {*controllerID, m_PlayerID};
    unsigned int const noController = 0;
    pub::Controller::_SendMessage(noController, pub::Controller::Message::PLAYER_MISSION_CHANGED, &message);
    if (subID == 0)
        subID = m_PlayerID;
    pub::Player::SetMsnID(m_PlayerID, m_LiveMissionID, subID, notify, notifyArg);
}

// Retail: 0x06f49090
void CContentPlayerState::CountRandomMissionCompleted(unsigned char missionType)
{
    std::map<unsigned char, int>::iterator entry = Stats.RandomMissionsCompleted.find(missionType);
    if (entry == Stats.RandomMissionsCompleted.end())
        Stats.RandomMissionsCompleted.insert(std::pair<unsigned char const, int>(missionType, 1));
    else
        ++entry->second;
}

// Retail: 0x06f49110
void CContentPlayerState::CountRandomMissionAborted(unsigned char missionType)
{
    std::map<unsigned char, int>::iterator entry = Stats.RandomMissionsAborted.find(missionType);
    if (entry == Stats.RandomMissionsAborted.end())
        Stats.RandomMissionsAborted.insert(std::pair<unsigned char const, int>(missionType, 1));
    else
        ++entry->second;
}

// Retail: 0x06f49190
void CContentPlayerState::CountRandomMissionFailed(unsigned char missionType)
{
    std::map<unsigned char, int>::iterator entry = Stats.RandomMissionsFailed.find(missionType);
    if (entry == Stats.RandomMissionsFailed.end())
        Stats.RandomMissionsFailed.insert(std::pair<unsigned char const, int>(missionType, 1));
    else
        ++entry->second;
}

// vnpcOwner is only the vnpc key. The original writes the vnpc state at the found record or,
// when none matches, one record past the end of the vector; here only a found record is
// written.
// Retail: 0x06f488b0
void CContentPlayerState::JoinMissionAsGroup(unsigned int controllerID, unsigned int vnpcOwner,
                                             IDString const* vnpc, bool notify,
                                             unsigned int notifyArg)
{
    if (vnpcOwner != 0 && !vnpc->IsEmpty())
    {
        for (std::vector<VnpcRecord>::iterator it = m_Vnpcs.begin(); it != m_Vnpcs.end(); ++it)
        {
            if (it->BaseID == vnpcOwner && it->NpcID == vnpc->ID)
            {
                it->MissionState = VNPC_MISSION_ACTIVE;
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
        pub::Controller::PlayerMissionChangedMessage const message = {controllerID, member->m_PlayerID};
        unsigned int const noController = 0;
        pub::Controller::_SendMessage(noController, pub::Controller::Message::PLAYER_MISSION_CHANGED, &message);
        unsigned int subID = m_PlayerID;
        if (subID == 0)
            subID = member->m_PlayerID;
        pub::Player::SetMsnID(member->m_PlayerID, member->m_LiveMissionID, subID, notify, notifyArg);
    }
}

// Retail: 0x06f48770
bool CContentPlayerState::FindVnpcMissionState(unsigned int baseID, unsigned int const* npcID,
                                         unsigned int* outValue) const
{
    for (std::vector<VnpcRecord>::const_iterator it = m_Vnpcs.begin(); it != m_Vnpcs.end(); ++it)
    {
        if (it->BaseID == baseID && it->NpcID == *npcID)
        {
            *outValue = it->MissionState;
            return true;
        }
    }
    return false;
}

// Retail: 0x06f48c60
unsigned int CContentPlayerState::GetVnpcTalkCount(unsigned int baseID, unsigned int npcID) const
{
    for (std::vector<VnpcRecord>::const_iterator it = m_Vnpcs.begin(); it != m_Vnpcs.end(); ++it)
    {
        if (it->BaseID == baseID && it->NpcID == npcID)
            return it->TalkCount;
    }
    return 0;
}

// Retail: 0x06f48c20
void CContentPlayerState::SetManeuverBehaviorID(unsigned int value)
{
    m_ManeuverBehaviorID = value;
}

// Retail: 0x06f48c40
void CContentPlayerState::SetManeuverTargetID(unsigned int value)
{
    m_ManeuverTargetID = value;
}

// Retail: 0x06f48c10
unsigned int CContentPlayerState::GetManeuverBehaviorID() const
{
    return m_ManeuverBehaviorID;
}

// Retail: 0x06f48c30
unsigned int CContentPlayerState::GetManeuverTargetID() const
{
    return m_ManeuverTargetID;
}

// Retail: 0x06f48fb0
void CContentPlayerState::CountShipTypeKilled(unsigned int shipArchID)
{
    std::map<unsigned int, int>::iterator entry = Stats.ShipTypesKilled.find(shipArchID);
    if (entry == Stats.ShipTypesKilled.end())
        Stats.ShipTypesKilled.insert(std::pair<unsigned int const, int>(shipArchID, 1));
    else
        ++entry->second;
}

// Retail: 0x06f49f90
bool IsContentSystemOccupied(unsigned int systemID)
{
    CSystemInfo* system = FindSystemInfo(&systemID);
    return !system->GetPlayers()->empty();
}

// Retail: 0x06f47850
void CContentPlayerShip::ResetHostileState()
{
    m_InCombat = 0;
    m_CalmSince = (double)(-1.0f);
    m_HostileContactCount = 0;
}

// Retail: 0x06f47840
double CContentPlayerShip::GetCalmSince() const
{
    return m_CalmSince;
}

// Retail: 0x06f47870
int CContentPlayerShip::GetHostileContactCount() const
{
    return m_HostileContactCount;
}

// The ship's system is not null-tested. The squared distance y*y + z*z + x*x (x87; double
// here) is compared with 2500^2; unordered skips. A listed contact is refreshed -- in single
// player only while the object's attitude towards the ship is not above -0.6; an unlisted
// object with attitude <= -0.6 is appended and counted. Contacts not seen this pass are
// erased. Leaving combat sets m_CalmSince to the game time and unmutes the system's NPC ships;
// entering it sets m_CalmSince = -1.0 and mutes them.
// Retail: 0x06f47590
void CContentPlayerShip::UpdateHostileContacts(float deltaTime)
{
    for (std::list<HostileContact>::iterator it = m_HostileContacts.begin();
         it != m_HostileContacts.end(); ++it)
    {
        it->TimeSinceSeen = it->TimeSinceSeen + deltaTime;
    }

    CSystemInfo* shipSystem = GetSystem();
    Vector position;
    GetPosition(&position);
    for (std::list<CContentSpaceObj*>::const_iterator objIt = shipSystem->GetSpaceObjs().begin();
         objIt != shipSystem->GetSpaceObjs().end(); ++objIt)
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
            if (contact->Object == object)
                break;
        }

        if (contact != m_HostileContacts.end())
        {
            if (pub::SinglePlayer())
            {
                int shipRep = ReputationHandle->GetReputation();
                int objectRep = object->ReputationHandle->GetReputation();
                float attitude = 0.0f;
                pub::Reputation::GetAttitude(objectRep, shipRep, attitude);
                if (attitude > -0.6f)
                    continue;
            }
            contact->TimeNear = deltaTime + contact->TimeNear;
            contact->TimeSinceSeen = 0.0f;
            continue;
        }

        int shipRep = ReputationHandle->GetReputation();
        int objectRep = object->ReputationHandle->GetReputation();
        float attitude = 0.0f;
        pub::Reputation::GetAttitude(objectRep, shipRep, attitude);
        if (!(attitude <= -0.6f))
            continue;
        HostileContact newContact;
        newContact.Object = object;
        newContact.TimeNear = deltaTime;
        newContact.TimeSinceSeen = 0.0f;
        m_HostileContacts.push_back(newContact);
        ++m_HostileContactCount;
    }

    std::list<HostileContact>::iterator it = m_HostileContacts.begin();
    while (it != m_HostileContacts.end())
    {
        if (it->TimeSinceSeen == 0.0f)
            ++it;
        else
            it = m_HostileContacts.erase(it);
    }

    if (m_HostileContacts.empty())
    {
        if (m_InCombat == 0)
            return;
        m_InCombat = 0;
        m_CalmSince = GetContentGameTime();
        m_HostileContactCount = 0;
        CSystemInfo* calmSystem = GetSystem();
        if (calmSystem != nullptr)
            calmSystem->SetNpcShipsCommEnabled(true);
        return;
    }

    if (m_InCombat != 0)
        return;
    m_InCombat = 1;
    m_CalmSince = (double)(-1.0f);
    CSystemInfo* hostileSystem = GetSystem();
    if (hostileSystem != nullptr)
        hostileSystem->SetNpcShipsCommEnabled(false);
}
