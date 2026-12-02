// The server's runtime base and room database (BaseDB): the records for each base's NPC
// characters and their behaviours, ambient scripts, mission-vendor offers and news broadcasts,
// and the sessions that asked for a base's or room's info. Changing a record pushes the change
// to every session that passes its filter. The pub::GF exports create and destroy the records.
//
// See src/include/server_basedb.h for the object model and the RTTI evidence.
//
// Retail: Server.dll, Server\gf\BaseDB.cpp.

#include "../../include/server_basedb.h"
#include "../../include/server_pub.h"          // Players, PlayerDB
#include "../../include/server_playerdata.h" // PlayerData
#include "../../include/common_reputation.h"      // Reputation::Vibe::GetName
#include "../../include/common_misc.h"            // malloc_strcpy, malloc_wstrcpy
#include "../../include/common_net.h"             // MarshalBuffer
#include "../../include/common_id.h"              // CreateID
#include "../../include/common_text.h"            // FmtStr
#include "../../include/rpc_iclient.h"            // IClient
#include "../../include/dacom.h"                  // FDUMP
#include "../server_internal.h"
#include <cstring>
#include <stdexcept>

namespace
{
    char const* const g_BaseDBFile = "E:\\FL\\Scratch\\Source\\Server\\gf\\BaseDB.cpp";

    // The five handle pools (see HandlePool). Static storage is zero-filled,
    // which is all their __xc initializers LAB_06d118a0 / 06d122d0 / 06d12500 /
    // 06d13050 / 06d13330 do.
    HandlePool g_CharacterHandles;     // DAT_06d8e328
    HandlePool g_BehaviorHandles;      // DAT_06d8e120
    HandlePool g_AmbientScriptHandles; // DAT_06d8df18
    HandlePool g_MissionVendorHandles; // DAT_06d8dd10
    HandlePool g_NewsHandles;          // DAT_06d8db08

    // FUN_06d15f90: std::bitset<4096>'s _Xran -- builds
    // std::out_of_range("invalid bitset<N> position") and throws it (ThrowInfo
    // DAT_06d727ac). It never returns.
    void ThrowBitsetPosition()
    {
        throw std::out_of_range("invalid bitset<N> position");
    }

}

// ============================================================================
// SessionList
// ============================================================================

// See SessionList::free in server_basedb.h (.text:06ce57a0, ICF-folded
// OwnerList<CargoDesc>::free).
void SessionList::Free()
{
    // Every payload is deleted and its slot nulled.
    MetaNode<unsigned int>* node = nullptr;
    while (m_List.Traverse(node, true))
    {
        delete node->data;
        node->data = nullptr;
    }
    m_List.Free();
}

// FUN_06d11670.
bool SessionList::Contains(unsigned int sessionID) const
{
    MetaNode<unsigned int>* node = m_List.GetHead();
    while (node != nullptr)
    {
        if (*node->data == sessionID)
            break;
        node = node->next;
    }
    return node != nullptr;
}

// FUN_06d116b0.
void SessionList::Add(unsigned int sessionID)
{
    if (Contains(sessionID))
        return;
    unsigned int* payload = new unsigned int;
    *payload = sessionID;
    m_List.Append(payload);
}

// FUN_06d11720: the payload is deleted before the node is unlinked.
void SessionList::Remove(unsigned int sessionID)
{
    MetaNode<unsigned int>* node = m_List.GetHead();
    while (node != nullptr)
    {
        if (*node->data == sessionID)
            break;
        node = node->next;
    }
    if (node == nullptr)
        return;
    delete node->data;
    m_List.Remove(node);
}

// ============================================================================
// Record vtable slots. The IClient pointer is called through with no null test in all
// ten.
// ============================================================================

// FUN_06d118c0 (IClient +0x78).
void CCharacterRecord::SendUpdate(unsigned int sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    m_Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateChar(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// LAB_06d11910 (IClient +0x74).
void CCharacterRecord::SendDestroy(unsigned int sessionID)
{
    g_ClientInterface->SendServerGFDestroyCharacter(sessionID, m_Props.m_RoomID, m_Props.m_Key);
}

// FUN_06d11950 (IClient +0x80).
void CBehaviorRecord::SendUpdate(unsigned int sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    m_Props.Marshal(&buf);
    g_ClientInterface->SendServerGFScriptBehavior(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// LAB_06d119a0 (IClient +0x84).
void CBehaviorRecord::SendDestroy(unsigned int sessionID)
{
    g_ClientInterface->SendServerGFDestroyScriptBehavior(sessionID, m_Props.m_LocationID, (unsigned int)m_Props.m_BehaviorID);
}

// FUN_06d119d0 (IClient +0x8c).
void CAmbientScriptRecord::SendUpdate(unsigned int sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    m_Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateAmbientScript(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// LAB_06d11a20 (IClient +0x90).
void CAmbientScriptRecord::SendDestroy(unsigned int sessionID)
{
    g_ClientInterface->SendServerGFDestroyAmbientScript(sessionID, m_Props.m_RoomID, (unsigned int)m_Props.m_Key);
}

// FUN_06d11a50 (IClient +0x9c).
void CMissionComputerRecord::SendUpdate(unsigned int sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    m_Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateMissionComputer(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// LAB_06d11aa0 (IClient +0x98).
void CMissionComputerRecord::SendDestroy(unsigned int sessionID)
{
    g_ClientInterface->SendServerGFDestroyMissionComputer(sessionID, m_Props.m_BaseID, (unsigned int)m_Props.m_Key);
}

// FUN_06d11ad0 (IClient +0xb0).
void CNewsBroadcastRecord::SendUpdate(unsigned int sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    m_Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateNewsBroadcast(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// LAB_06d11b20 (IClient +0xac).
void CNewsBroadcastRecord::SendDestroy(unsigned int sessionID)
{
    g_ClientInterface->SendServerGFDestroyNewsBroadcast(sessionID, m_Props.m_BaseID, (unsigned int)m_Props.m_Key);
}

// FUN_06d167a0.
void AmbientScriptList::SendAll(unsigned int sessionID, unsigned int roomID)
{
    MetaNode<CAmbientScriptRecord>* node = nullptr;
    while (m_Records.Traverse(node, true))
    {
        CAmbientScriptRecord* record = node->data;
        if (CBroadcastRecord::SessionPasses(sessionID, record->m_Filter))
            record->SendUpdate(sessionID);
    }
    g_ClientInterface->SendServerGFCompleteAmbientScriptList(sessionID, roomID);
}

// ============================================================================
// HandlePool
// ============================================================================

// FUN_06d15d80.
void HandlePool::Set(unsigned int position, bool value)
{
    if (position > 0xfff)
        ThrowBitsetPosition();
    if (value)
        m_Bits[position >> 5] |= 1u << (position & 0x1f);
    else
        m_Bits[position >> 5] &= ~(1u << (position & 0x1f));
}

// FUN_06d15720: returns the handle (bit + 1), or -1 when the pool is full. The range
// throw is unreachable after a wrap.
int HandlePool::Allocate()
{
    bool searching = true;
    unsigned int position = m_Last + 1;
    if (position >= 0x1000)
        position = 0;
    for (;;)
    {
        if (position >= 0x1000)
            ThrowBitsetPosition();
        if (!Test(position))
        {
            if (!searching)
                return -1;
            Set(position, true);
            m_Last = position;
            return (int)position + 1;
        }
        if (!searching)
            return -1;
        ++position;
        if (position >= 0x1000)
            position = 0;
        else if (position == m_Last)
            searching = false;
    }
}

// The copy inlined in FUN_06d122f0 and three siblings: identical scan, but the handle is
// the bit index itself and stays 0xffffffff when the scan gives up. The caller creates
// its record either way.
unsigned int HandlePool::AllocateIndex()
{
    bool searching = true;
    unsigned int position = m_Last + 1;
    if (position >= 0x1000)
        position = 0;
    for (;;)
    {
        if (position >= 0x1000)
            ThrowBitsetPosition();
        if (!Test(position))
        {
            if (!searching)
                return 0xffffffff;
            Set(position, true);
            m_Last = position;
            return position;
        }
        if (!searching)
            return 0xffffffff;
        ++position;
        if (position >= 0x1000)
            position = 0;
        else if (position == m_Last)
            searching = false;
    }
}

// ============================================================================
// RoomEntry
// ============================================================================

// FUN_06d11b70.
RoomEntry::RoomEntry()
{
    Init();
}

// FUN_06d11c20.
RoomEntry::~RoomEntry()
{
    m_Characters.Clear();
    m_Behaviors.Clear();
    m_AmbientScripts.Clear();
    m_Sessions.Free();
    Init();
}

// FUN_06d11ec0. Retail then calls an empty member of the session list (an ICF fold,
// 06ce1090); nothing is emitted for it.
void RoomEntry::Init()
{
    m_BaseID = 0;
    m_RoomID = 0;
    m_Data = nullptr;
    m_Characters.m_Sessions = &m_Sessions;
    m_Behaviors.m_Sessions = &m_Sessions;
    m_AmbientScripts.m_Sessions = &m_Sessions;
}

// FUN_06d11ee0 (thiscall): the player's own character record for this room.
void RoomEntry::Enter(unsigned int sessionID)
{
    int const handle = g_CharacterHandles.Allocate();
    CCharacterRecord* record = new CCharacterRecord();     // new(0x70)
    record->m_Props.m_Key = (unsigned int)handle;
    record->m_Props.m_SessionID = sessionID;
    record->m_Props.m_RoomID = m_RoomID;
    record->m_Props.m_NameIDs = 0;
    record->m_Props.m_FactionID = 0xffffffff;
    PlayerData& slot = g_Players[sessionID];
    MallocWstrcpy(&record->m_Props.m_NameWide, slot.GetCharacterName());

    // A local copy of the 0x34-byte Costume at slot+0x2e4, then the four part ids, the
    // accessory count and the first `count` accessories -- not the whole struct.
    Costume const source = slot.GetCostume();
    record->m_Props.m_Cost.m_PartIDs[0] = source.m_PartIDs[0];
    record->m_Props.m_Cost.m_PartIDs[1] = source.m_PartIDs[1];
    record->m_Props.m_Cost.m_PartIDs[2] = source.m_PartIDs[2];
    record->m_Props.m_Cost.m_PartIDs[3] = source.m_PartIDs[3];
    record->m_Props.m_Cost.m_AccessoryCount = source.m_AccessoryCount;
    for (int index = 0; index < (int)record->m_Props.m_Cost.m_AccessoryCount; ++index)
        record->m_Props.m_Cost.m_AccessoryIDs[index] = source.m_AccessoryIDs[index];

    MallocStrcpy(&record->m_Props.m_Script, "scripts\\extras\\player_fidget.thn");
    record->m_Props.m_BehaviorID = 0xffffffff;
    record->m_Props.m_VoiceID = CreateID(slot.GetVoice());
    record->m_Props.m_NameAnsi = nullptr;
    record->m_Props.m_CharType = SETPOINT_CHAR_PC;
    record->m_Props.m_Posture = SETPOINT_POSTURE_STAND;
    record->m_Filter = 0;
    record->m_Dirty = true;

    m_Characters.m_Records.Append(record);

    // Every session of the room that the filter (FUN_06d11b50, inlined) admits.
    MetaNode<unsigned int>* session = nullptr;
    while (m_Characters.m_Sessions->Traverse(session, true))
    {
        unsigned int const sid = *session->data;
        if (CBroadcastRecord::SessionPasses(sid, record->m_Filter))
            record->SendUpdate(sid);
    }
    record->m_Dirty = false;
}

// FUN_06d120b0 (thiscall).
int RoomEntry::CreateCharacter(CharacterProperties const& props, unsigned int recordFilter)
{
    int const handle = g_CharacterHandles.Allocate();
    CCharacterRecord* record = new CCharacterRecord();        // new(0x70)
    record->m_Props = props;
    record->m_Props.m_Key = (unsigned int)handle;

    // The placement the description names (Props+0x18) is looked up by name in the room's
    // character placements; its posture (+0x38) goes to Props+0x20. A miss leaves the
    // index at -1 and retail reads placements[-1] regardless; no name at all keeps the
    // posture at -1.
    unsigned int posture = 0xffffffff;
    char const* const placementName = props.m_NameAnsi;
    if (placementName != nullptr)
    {
        int found = -1;
        int index = 0;
        for (;;)
        {
            // Re-read each pass.
            int const count = (int)m_Data->m_CharacterPlacements.size();
            if (index >= count)
                break;
            char const* const name = m_Data->m_CharacterPlacements.data()[index]->m_Name;
            if (name != nullptr && _stricmp(name, placementName) == 0)
            {
                found = index;
                break;
            }
            ++index;
        }
        CharPlaceInfo const* const placement = m_Data->m_CharacterPlacements.data()[found];
        char const* const foundName = placement->m_Name;
        posture = (unsigned int)placement->m_Posture;

        // A walk over the room's characters for one on the same placement that the filter
        // admits. Nothing reads the result.
        MetaNode<CCharacterRecord>* node = nullptr;
        while (m_Characters.m_Records.Traverse(node, true))
        {
            CCharacterRecord const* const other = node->data;
            if (other->m_Props.m_NameAnsi == nullptr || foundName == nullptr)
                continue;
            if (_stricmp(other->m_Props.m_NameAnsi, foundName) != 0)
                continue;
            if (recordFilter == 0 || other->m_Filter == 0 || other->m_Filter == recordFilter)
                break;
        }
    }

    record->m_Props.m_CharType = SETPOINT_CHAR_NPC;
    record->m_Props.m_Posture = posture;
    record->m_Filter = recordFilter;
    record->m_Dirty = true;
    m_Characters.m_Records.Append(record);

    MetaNode<unsigned int>* session = nullptr;
    while (m_Characters.m_Sessions->Traverse(session, true))
    {
        unsigned int const sid = *session->data;
        if (CBroadcastRecord::SessionPasses(sid, record->m_Filter))
            record->SendUpdate(sid);
    }
    record->m_Dirty = false;
    return handle;
}

// FUN_06d122f0 (thiscall).
unsigned int RoomEntry::CreateBehavior(ScriptBehavior const& props, unsigned int recordFilter)
{
    unsigned int const handle = g_BehaviorHandles.AllocateIndex();
    CBehaviorRecord* record = new CBehaviorRecord();                 // new(0x26c)
    record->m_Props = props;
    record->m_Props.m_BehaviorID = (int)handle;
    record->m_Filter = recordFilter;
    record->m_Dirty = true;
    m_Behaviors.m_Records.Append(record);

    MetaNode<unsigned int>* session = nullptr;
    while (m_Behaviors.m_Sessions->Traverse(session, true))
    {
        unsigned int const sid = *session->data;
        if (CBroadcastRecord::SessionPasses(sid, record->m_Filter))
            record->SendUpdate(sid);
    }
    record->m_Dirty = false;
    return handle;
}

// FUN_06d12520 (thiscall): FUN_06d122f0's twin on the ambient pool, a 0x20-byte
// AmbientScriptRecord and the list at room+0x40.
unsigned int RoomEntry::CreateAmbientScript(AmbientScriptProperties const& props, unsigned int recordFilter)
{
    unsigned int const handle = g_AmbientScriptHandles.AllocateIndex();
    CAmbientScriptRecord* record = new CAmbientScriptRecord();
    record->m_Props = props;
    record->m_Props.m_Key = (int)handle;
    record->m_Filter = recordFilter;
    record->m_Dirty = true;
    m_AmbientScripts.m_Records.Append(record);

    MetaNode<unsigned int>* session = nullptr;
    while (m_AmbientScripts.m_Sessions->Traverse(session, true))
    {
        unsigned int const sid = *session->data;
        if (CBroadcastRecord::SessionPasses(sid, record->m_Filter))
            record->SendUpdate(sid);
    }
    record->m_Dirty = false;
    return handle;
}

// FUN_06d127d0 (thiscall): the name of placement `index` (read unchecked), then the
// first character on that placement whose filter admits `filter` -- its key, else 0.
unsigned int RoomEntry::GetCharacterOnPlacement(unsigned int sessionFilter, int placementIndex) const
{
    char const* const placementName = m_Data->m_CharacterPlacements.data()[placementIndex]->m_Name;
    MetaNode<CCharacterRecord>* node = nullptr;
    while (m_Characters.m_Records.Traverse(node, true))
    {
        CCharacterRecord const* const record = node->data;
        if (record->m_Props.m_NameAnsi == nullptr || placementName == nullptr)
            continue;
        if (_stricmp(record->m_Props.m_NameAnsi, placementName) != 0)
            continue;
        if (sessionFilter == 0 || record->m_Filter == 0 || record->m_Filter == sessionFilter)
            return record->m_Props.m_Key;
    }
    return 0;
}

// ============================================================================
// BaseEntry
// ============================================================================

// FUN_06d12860.
BaseEntry::BaseEntry()
{
    Init();
}

// FUN_06d12900.
BaseEntry::~BaseEntry()
{
    delete[] m_Rooms;
    m_MissionVendors.Clear();
    m_NewsBroadcasts.Clear();
    m_Sessions.Free();
    Init();
}

// FUN_06d12b10, with the same empty ICF-folded call FUN_06d11ec0 has.
void BaseEntry::Init()
{
    m_BaseID = 0;
    m_Data = nullptr;
    m_Rooms = nullptr;
    m_NumRooms = 0;
    m_MissionVendors.m_Sessions = &m_Sessions;
    m_NewsBroadcasts.m_Sessions = &m_Sessions;
}

// FUN_06d12b30 (thiscall). No test of the allocation.
void BaseEntry::Load(BaseData* source)
{
    m_Data = source;
    m_BaseID = source->m_BaseID;
    m_NumRooms = (int)source->m_Rooms.size();
    m_Rooms = new RoomEntry[m_NumRooms];
    int index = 0;
    for (std::list<RoomData*>::iterator it = source->m_Rooms.begin(); it != source->m_Rooms.end(); ++it, ++index)
    {
        RoomData* const room = *it;
        m_Rooms[index].m_BaseID = room->m_BaseID;
        m_Rooms[index].m_RoomID = room->m_RoomID;
        m_Rooms[index].m_Data = room;
    }
}

// FUN_06d12be0 (thiscall). No default start room FDUMPs and carries on. Room by room,
// the first behaviour record with a non-zero StartRoomLocationId overrides it. IClient
// +0x70.
void BaseEntry::SendStartRoom(unsigned int sessionID)
{
    unsigned int const defaultRoom = m_Data->m_StartRoomID;
    if (defaultRoom == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: No start room in base %u\n", g_BaseDBFile, 0x454, m_Data->m_BaseID);
    }

    unsigned int startRoom = defaultRoom;
    for (int index = 0; index < m_NumRooms; ++index)
    {
        MetaNode<CBehaviorRecord>* node = m_Rooms[index].m_Behaviors.m_Records.GetHead();
        while (node != nullptr && node->data->m_Props.m_StartRoomLocationID == 0)
            node = node->next;
        if (node != nullptr)
        {
            startRoom = node->data->m_Props.m_StartRoomLocationID;
            break;
        }
    }

    g_ClientInterface->SendServerSetStartRoom(sessionID, m_BaseID, startRoom);
}

// FUN_06d13070 (thiscall): FUN_06d122f0's twin on the mission-vendor pool, a 0x6c-byte
// MissionComputerRecord and the list at base+0x14.
unsigned int BaseEntry::CreateMissionVendor(MissionVendorProperties const& props, unsigned int recordFilter)
{
    unsigned int const handle = g_MissionVendorHandles.AllocateIndex();
    CMissionComputerRecord* record = new CMissionComputerRecord();
    record->m_Props = props;
    record->m_Props.m_Key = (int)handle;
    record->m_Filter = recordFilter;
    record->m_Dirty = true;
    m_MissionVendors.m_Records.Append(record);

    MetaNode<unsigned int>* session = nullptr;
    while (m_MissionVendors.m_Sessions->Traverse(session, true))
    {
        unsigned int const sid = *session->data;
        if (CBroadcastRecord::SessionPasses(sid, record->m_Filter))
            record->SendUpdate(sid);
    }
    record->m_Dirty = false;
    return handle;
}

// FUN_06d13270 (thiscall): IClient +0xa4.
void BaseEntry::MissionVendorAcceptance(unsigned long handle, bool accepted, FmtStr const& reason,
                                           unsigned int sessionID)
{
    MissionVendorAcceptanceInfo acceptance;
    acceptance.m_Key = (int)handle;
    acceptance.m_TargetID = m_BaseID;
    acceptance.m_Accepted = accepted;
    acceptance.m_Reason = reason;
    MarshalBuffer buf;
    buf.UseDefault();
    acceptance.Marshal(&buf);
    g_ClientInterface->SendServerGFMissionVendorAcceptance(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// FUN_06d13350: the news twin (0x6c-byte NewsBroadcastRecord, list at base+0x2c).
unsigned int BaseEntry::CreateNewsBroadcast(NewsBroadcastProperties const& props, unsigned int recordFilter)
{
    unsigned int const handle = g_NewsHandles.AllocateIndex();
    CNewsBroadcastRecord* record = new CNewsBroadcastRecord();
    record->m_Props = props;
    record->m_Props.m_Key = (int)handle;
    record->m_Filter = recordFilter;
    record->m_Dirty = true;
    m_NewsBroadcasts.m_Records.Append(record);

    MetaNode<unsigned int>* session = nullptr;
    while (m_NewsBroadcasts.m_Sessions->Traverse(session, true))
    {
        unsigned int const sid = *session->data;
        if (CBroadcastRecord::SessionPasses(sid, record->m_Filter))
            record->SendUpdate(sid);
    }
    record->m_Dirty = false;
    return handle;
}

// ============================================================================
// BaseDB
// ============================================================================

namespace
{
    // DAT_06d8da70 (__xc initializer FUN_06d15620, atexit thunk FUN_06d15640).
    BaseDB g_BaseDB;
}

// FUN_06d15650.
BaseDB* GetBaseDB()
{
    return &g_BaseDB;
}

// FUN_06d18840.
void Server_SubsystemInit()
{
    GetBaseDB()->Init();
}

// FUN_06d18850.
void Server_SubsystemShutdown()
{
    GetBaseDB()->Shutdown();
}

// FUN_06d18860.
void Server_SubsystemUpdate(float deltaTime)
{
    GetBaseDB()->Update(deltaTime);
}

// FUN_06d13550.
BaseDB::BaseDB()
    : m_Bases(nullptr)
    , m_NumBases(0)
{
}

// FUN_06d13960.
BaseDB::~BaseDB()
{
    m_BaseMap.clear();
    m_LocationMap.clear();
    m_CharacterMap.clear();
    m_BehaviorMap.clear();
    m_MissionVendorMap.clear();
    m_NewsMap.clear();
    m_AmbientScriptMap.clear();
    delete[] m_Bases;
    m_Bases = nullptr;
    m_NumBases = 0;
}

// FUN_06d13cc0. No latch, no null test of the list, no clearing beforehand.
void BaseDB::Init()
{
    std::list<BaseData*>* const list = BaseDataListGet()->GetBaseDataList();
    m_NumBases = (int)list->size();
    m_Bases = new BaseEntry[m_NumBases];
    int index = 0;
    for (std::list<BaseData*>::iterator it = list->begin(); it != list->end(); ++it, ++index)
        m_Bases[index].Load(*it);

    for (int baseIndex = 0; baseIndex < m_NumBases; ++baseIndex)
    {
        BaseEntry* const base = &m_Bases[baseIndex];
        m_BaseMap.insert(std::map<unsigned int, BaseEntry*>::value_type(base->m_BaseID, base));
        for (int roomIndex = 0; roomIndex < base->m_NumRooms; ++roomIndex)
        {
            RoomEntry* const room = &base->m_Rooms[roomIndex];
            m_LocationMap.insert(std::map<unsigned int, RoomEntry*>::value_type(room->m_RoomID, room));
        }
    }
}

// FUN_06d13bf0.
void BaseDB::Shutdown()
{
    m_BaseMap.clear();
    m_LocationMap.clear();
    m_CharacterMap.clear();
    m_BehaviorMap.clear();
    m_MissionVendorMap.clear();
    m_NewsMap.clear();
    m_AmbientScriptMap.clear();
    delete[] m_Bases;
    m_Bases = nullptr;
    m_NumBases = 0;
}

// FUN_06d13ef0 (thiscall). The float is never read. For every base with a subscriber,
// every room with a subscriber re-broadcasts its dirty records (FUN_06d17120); then, when
// the base still has a subscriber (re-tested), its dirty mission-vendor and news records.
void BaseDB::Update(float deltaTime)
{
    (void)deltaTime;
    for (int baseIndex = 0; baseIndex < m_NumBases; ++baseIndex)
    {
        BaseEntry* const base = &m_Bases[baseIndex];
        if (base->m_Sessions.empty())
            continue;

        for (int roomIndex = 0; roomIndex < base->m_NumRooms; ++roomIndex)
        {
            RoomEntry* const room = &base->m_Rooms[roomIndex];
            if (room->m_Sessions.empty())
                continue;

            MetaNode<CCharacterRecord>* character = nullptr;
            while (room->m_Characters.m_Records.Traverse(character, true))
            {
                CCharacterRecord* const record = character->data;
                if (!record->m_Dirty)
                    continue;
                room->m_Characters.Broadcast(record);
                record->m_Dirty = false;
            }

            MetaNode<CBehaviorRecord>* behavior = nullptr;
            while (room->m_Behaviors.m_Records.Traverse(behavior, true))
            {
                CBehaviorRecord* const record = behavior->data;
                if (record->m_Dirty)
                {
                    room->m_Behaviors.Broadcast(record);
                    record->m_Dirty = false;
                }
            }

            MetaNode<CAmbientScriptRecord>* ambient = nullptr;
            while (room->m_AmbientScripts.m_Records.Traverse(ambient, true))
            {
                CAmbientScriptRecord* const record = ambient->data;
                if (record->m_Dirty)
                {
                    room->m_AmbientScripts.Broadcast(record);
                    record->m_Dirty = false;
                }
            }
        }

        if (base->m_Sessions.empty())
            continue;

        MetaNode<CMissionComputerRecord>* offer = nullptr;
        while (base->m_MissionVendors.m_Records.Traverse(offer, true))
        {
            CMissionComputerRecord* const record = offer->data;
            if (!record->m_Dirty)
                continue;
            base->m_MissionVendors.Broadcast(record);
            record->m_Dirty = false;
        }

        MetaNode<CNewsBroadcastRecord>* news = nullptr;
        while (base->m_NewsBroadcasts.m_Records.Traverse(news, true))
        {
            CNewsBroadcastRecord* const record = news->data;
            if (!record->m_Dirty)
                continue;
            base->m_NewsBroadcasts.Broadcast(record);
            record->m_Dirty = false;
        }
    }
}

// FUN_06d140f0.
BaseEntry* BaseDB::FindBase(unsigned int id)
{
    std::map<unsigned int, BaseEntry*>::iterator it = m_BaseMap.find(id);
    if (it != m_BaseMap.end())
        return it->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Base %u is invalid\n", g_BaseDBFile, 0x659, id);
    return nullptr;
}

// FUN_06d14170.
RoomEntry* BaseDB::FindLocation(unsigned int id)
{
    std::map<unsigned int, RoomEntry*>::iterator it = m_LocationMap.find(id);
    if (it != m_LocationMap.end())
        return it->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %u is invalid\n", g_BaseDBFile, 0x66d, id);
    return nullptr;
}

// FUN_06d14230 (from IServerImpl::BaseEnter): RoomData::load on every room. SessionId is
// pushed but never read.
void BaseDB::LoadBase(unsigned int sessionID, unsigned int id)
{
    (void)sessionID;
    std::map<unsigned int, BaseEntry*>::iterator it = m_BaseMap.find(id);
    if (it == m_BaseMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Base %u is invalid\n", g_BaseDBFile, 0x659, id);
        return;
    }
    BaseEntry* const base = it->second;
    if (base == nullptr)
        return;
    for (int index = 0; index < base->m_NumRooms; ++index)
    {
        // Retail tests the element address.
        RoomEntry* const room = &base->m_Rooms[index];
        if (room != nullptr)
            room->m_Data->Load();
    }
}

// FUN_06d142c0: FUN_06d14230 with RoomData::unload. SessionId unused.
void BaseDB::UnloadBase(unsigned int sessionID, unsigned int id)
{
    (void)sessionID;
    std::map<unsigned int, BaseEntry*>::iterator it = m_BaseMap.find(id);
    if (it == m_BaseMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Base %u is invalid\n", g_BaseDBFile, 0x659, id);
        return;
    }
    BaseEntry* const base = it->second;
    if (base == nullptr)
        return;
    for (int index = 0; index < base->m_NumRooms; ++index)
    {
        // Retail tests the element address.
        RoomEntry* const room = &base->m_Rooms[index];
        if (room != nullptr)
            room->m_Data->Unload();
    }
}

// FUN_06d14350.
void BaseDB::EnterLocation(unsigned int sessionID, unsigned int id)
{
    std::map<unsigned int, RoomEntry*>::iterator it = m_LocationMap.find(id);
    if (it == m_LocationMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %u is invalid\n", g_BaseDBFile, 0x66d, id);
        return;
    }
    if (it->second != nullptr)
        it->second->Enter(sessionID);
}

// FUN_06d143e0: removes the session's own character record from the room, then clears
// pool bit (handle - 1) whether or not the record was found. m_CharacterMap is not touched.
void BaseDB::ExitLocation(unsigned int sessionID, unsigned int id)
{
    std::map<unsigned int, RoomEntry*>::iterator it = m_LocationMap.find(id);
    if (it == m_LocationMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %u is invalid\n", g_BaseDBFile, 0x66d, id);
        return;
    }
    RoomEntry* const room = it->second;
    if (room == nullptr)
        return;

    unsigned int handle = 0;
    MetaNode<CCharacterRecord>* node = nullptr;
    while (room->m_Characters.m_Records.Traverse(node, true))
    {
        if (node->data->m_Props.m_SessionID == sessionID)
        {
            handle = node->data->m_Props.m_Key;
            break;
        }
    }
    if ((handle & 0x3fffffff) == 0)
        return;

    node = nullptr;
    while (room->m_Characters.m_Records.Traverse(node, true))
    {
        CCharacterRecord* const record = node->data;
        if (!record->Matches(handle))
            continue;
        MetaNode<unsigned int>* session = nullptr;
        while (room->m_Characters.m_Sessions->Traverse(session, true))
        {
            unsigned int const sid = *session->data;
            if (CBroadcastRecord::SessionPasses(sid, record->m_Filter))
                record->SendDestroy(sid);
        }
        delete record;
        room->m_Characters.m_Records.Remove(node);
        break;
    }
    g_CharacterHandles.Set(handle - 1, false);
}

// FUN_06d14570: !bFull unsubscribes; a new subscriber gets the start room, the offers
// (IClient +0xa0 ends the list) and the news (IClient +0xb4).
void BaseDB::BaseInfo(unsigned int sessionID, unsigned int id, bool full)
{
    std::map<unsigned int, BaseEntry*>::iterator it = m_BaseMap.find(id);
    if (it == m_BaseMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Base %u is invalid\n", g_BaseDBFile, 0x659, id);
        return;
    }
    BaseEntry* const base = it->second;
    if (base == nullptr)
        return;
    if (!full)
    {
        base->m_Sessions.Remove(sessionID);
        return;
    }
    if (base->m_Sessions.Contains(sessionID))
        return;
    base->m_Sessions.Add(sessionID);
    base->SendStartRoom(sessionID);

    unsigned int const baseID = base->m_BaseID;
    MetaNode<CMissionComputerRecord>* offer = nullptr;
    while (base->m_MissionVendors.m_Records.Traverse(offer, true))
    {
        if (CBroadcastRecord::SessionPasses(sessionID, offer->data->m_Filter))
            offer->data->SendUpdate(sessionID);
    }
    g_ClientInterface->SendServerGFCompleteMissionComputerList(sessionID, baseID);

    MetaNode<CNewsBroadcastRecord>* news = nullptr;
    while (base->m_NewsBroadcasts.m_Records.Traverse(news, true))
    {
        if (CBroadcastRecord::SessionPasses(sessionID, news->data->m_Filter))
            news->data->SendUpdate(sessionID);
    }
    g_ClientInterface->SendServerGFCompleteNewsBroadcastList(sessionID, baseID);
}

// FUN_06d146e0: the room twin of BaseInfo -- characters (IClient +0x7c), behaviours
// (+0x88), ambient scripts (FUN_06d167a0, +0x94).
void BaseDB::LocationInfo(unsigned int sessionID, unsigned int id, bool full)
{
    std::map<unsigned int, RoomEntry*>::iterator it = m_LocationMap.find(id);
    if (it == m_LocationMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %u is invalid\n", g_BaseDBFile, 0x66d, id);
        return;
    }
    RoomEntry* const room = it->second;
    if (room == nullptr)
        return;
    if (!full)
    {
        room->m_Sessions.Remove(sessionID);
        return;
    }
    if (room->m_Sessions.Contains(sessionID))
        return;
    room->m_Sessions.Add(sessionID);

    MetaNode<CCharacterRecord>* character = nullptr;
    while (room->m_Characters.m_Records.Traverse(character, true))
    {
        if (CBroadcastRecord::SessionPasses(sessionID, character->data->m_Filter))
            character->data->SendUpdate(sessionID);
    }
    g_ClientInterface->SendServerGFCompleteCharList(sessionID, room->m_RoomID);

    MetaNode<CBehaviorRecord>* behavior = nullptr;
    while (room->m_Behaviors.m_Records.Traverse(behavior, true))
    {
        if (CBroadcastRecord::SessionPasses(sessionID, behavior->data->m_Filter))
            behavior->data->SendUpdate(sessionID);
    }
    g_ClientInterface->SendServerGFCompleteScriptBehaviorList(sessionID, room->m_RoomID);

    room->m_AmbientScripts.SendAll(sessionID, room->m_RoomID);
}

// FUN_06d14870: a missing room FDUMPs and goes on with a null room, which retail then
// calls through.
int BaseDB::CreateCharacter(CharacterProperties const& props, unsigned int recordFilter)
{
    RoomEntry* room = nullptr;
    std::map<unsigned int, RoomEntry*>::iterator it = m_LocationMap.find(props.m_RoomID);
    if (it != m_LocationMap.end())
        room = it->second;
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %u is invalid\n", g_BaseDBFile, 0x66d, props.m_RoomID);
    int const handle = room->CreateCharacter(props, recordFilter);
    m_CharacterMap.insert(std::map<unsigned int, RoomEntry*>::value_type((unsigned int)handle, room));
    return handle;
}

// FUN_06d149c0: a miss FDUMPs and goes on; then the map is searched again for the erase
// (a second FDUMP on a miss).
void BaseDB::DestroyCharacter(unsigned int handle)
{
    std::map<unsigned int, RoomEntry*>::iterator it = m_CharacterMap.find(handle);
    if (it == m_CharacterMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find npc character %u\n", g_BaseDBFile, 0x720, handle);
    }
    else if (it->second != nullptr)
    {
        it->second->m_Characters.Remove(handle);
        g_CharacterHandles.Set(handle - 1, false);
    }
    it = m_CharacterMap.find(handle);
    if (it == m_CharacterMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find npc character %u\n", g_BaseDBFile, 0x739, handle);
        return;
    }
    m_CharacterMap.erase(it);
}

// FUN_06d14ac0: the record lookup may yield null; retail writes through it regardless.
void BaseDB::SetCharacterBehavior(unsigned int handle, unsigned long behavior)
{
    std::map<unsigned int, RoomEntry*>::iterator it = m_CharacterMap.find(handle);
    if (it == m_CharacterMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find npc character %u\n", g_BaseDBFile, 0x720, handle);
        return;
    }
    RoomEntry* const room = it->second;
    if (room == nullptr)
        return;
    CCharacterRecord* record = nullptr;
    MetaNode<CCharacterRecord>* node = nullptr;
    while (room->m_Characters.m_Records.Traverse(node, true))
    {
        if (node->data->Matches(handle))
        {
            record = node->data;
            break;
        }
    }
    record->m_Props.m_BehaviorID = (unsigned int)behavior;
    record->m_Dirty = true;
}

// FUN_06d14b70: FUN_06d14870 for behaviours.
unsigned int BaseDB::CreateBehavior(ScriptBehavior const& props, unsigned int recordFilter)
{
    RoomEntry* room = nullptr;
    std::map<unsigned int, RoomEntry*>::iterator it = m_LocationMap.find(props.m_LocationID);
    if (it != m_LocationMap.end())
        room = it->second;
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %u is invalid\n", g_BaseDBFile, 0x66d, props.m_LocationID);
    unsigned int const handle = room->CreateBehavior(props, recordFilter);
    m_BehaviorMap.insert(std::map<unsigned int, RoomEntry*>::value_type(handle, room));
    return handle;
}

// FUN_06d14cc0: FUN_06d149c0 for behaviours; the pool bit is the handle itself.
void BaseDB::DestroyBehavior(unsigned long handle)
{
    unsigned int const key = (unsigned int)handle;
    std::map<unsigned int, RoomEntry*>::iterator it = m_BehaviorMap.find(key);
    if (it == m_BehaviorMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find behavior %u\n", g_BaseDBFile, 0x774, key);
    }
    else if (it->second != nullptr)
    {
        it->second->m_Behaviors.Remove(key);
        g_BehaviorHandles.Set(key, false);
    }
    it = m_BehaviorMap.find(key);
    if (it == m_BehaviorMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find behavior %u\n", g_BaseDBFile, 0x78d, key);
        return;
    }
    m_BehaviorMap.erase(it);
}

// FUN_06d14dc0: a missing base is passed on as null.
unsigned int BaseDB::CreateMissionVendor(MissionVendorProperties const& props, unsigned int recordFilter)
{
    BaseEntry* base = nullptr;
    std::map<unsigned int, BaseEntry*>::iterator it = m_BaseMap.find(props.m_BaseID);
    if (it != m_BaseMap.end())
        base = it->second;
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Base %u is invalid\n", g_BaseDBFile, 0x659, props.m_BaseID);
    unsigned int const handle = base->CreateMissionVendor(props, recordFilter);
    m_MissionVendorMap.insert(std::map<unsigned int, BaseEntry*>::value_type(handle, base));
    return handle;
}

// FUN_06d14f10: as DestroyBehavior.
void BaseDB::DestroyMissionVendor(unsigned long handle)
{
    unsigned int const key = (unsigned int)handle;
    std::map<unsigned int, BaseEntry*>::iterator it = m_MissionVendorMap.find(key);
    if (it == m_MissionVendorMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find mission vendor offer %u\n", g_BaseDBFile, 0x7b2, key);
    }
    else if (it->second != nullptr)
    {
        it->second->m_MissionVendors.Remove(key);
        g_MissionVendorHandles.Set(key, false);
    }
    it = m_MissionVendorMap.find(key);
    if (it == m_MissionVendorMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find mission vendor offer %u\n", g_BaseDBFile, 0x7cb, key);
        return;
    }
    m_MissionVendorMap.erase(it);
}

// FUN_06d15010: a missing base FDUMPs and goes on with a null base, whose list retail
// then reads.
int BaseDB::CountMissionVendors(unsigned int id, unsigned int sessionFilter)
{
    BaseEntry* base = nullptr;
    std::map<unsigned int, BaseEntry*>::iterator it = m_BaseMap.find(id);
    if (it != m_BaseMap.end())
        base = it->second;
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Base %u is invalid\n", g_BaseDBFile, 0x659, id);
    int count = 0;
    MetaNode<CMissionComputerRecord>* node = nullptr;
    while (base->m_MissionVendors.m_Records.Traverse(node, true))
    {
        unsigned int const recordFilter = node->data->m_Filter;
        if (sessionFilter == 0 || recordFilter == 0 || recordFilter == sessionFilter)
            ++count;
    }
    return count;
}

// FUN_06d150a0.
void BaseDB::MissionVendorAcceptance(unsigned long handle, bool accepted, FmtStr const& reason,
                                       unsigned int sessionID)
{
    std::map<unsigned int, BaseEntry*>::iterator it = m_MissionVendorMap.find((unsigned int)handle);
    if (it == m_MissionVendorMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find mission vendor offer %u\n", g_BaseDBFile, 0x7b2,
              (unsigned int)handle);
        return;
    }
    if (it->second != nullptr)
        it->second->MissionVendorAcceptance(handle, accepted, reason, sessionID);
}

// FUN_06d15140: as CreateMissionVendor.
unsigned int BaseDB::CreateNewsBroadcast(NewsBroadcastProperties const& props, unsigned int recordFilter)
{
    BaseEntry* base = nullptr;
    std::map<unsigned int, BaseEntry*>::iterator it = m_BaseMap.find(props.m_BaseID);
    if (it != m_BaseMap.end())
        base = it->second;
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Base %u is invalid\n", g_BaseDBFile, 0x659, props.m_BaseID);
    unsigned int const handle = base->CreateNewsBroadcast(props, recordFilter);
    m_NewsMap.insert(std::map<unsigned int, BaseEntry*>::value_type(handle, base));
    return handle;
}

// FUN_06d15290: as DestroyBehavior.
void BaseDB::DestroyNewsBroadcast(unsigned long handle)
{
    unsigned int const key = (unsigned int)handle;
    std::map<unsigned int, BaseEntry*>::iterator it = m_NewsMap.find(key);
    if (it == m_NewsMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find news broadcast %u\n", g_BaseDBFile, 0x809, key);
    }
    else if (it->second != nullptr)
    {
        it->second->m_NewsBroadcasts.Remove(key);
        g_NewsHandles.Set(key, false);
    }
    it = m_NewsMap.find(key);
    if (it == m_NewsMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find news broadcast %u\n", g_BaseDBFile, 0x822, key);
        return;
    }
    m_NewsMap.erase(it);
}

// FUN_06d15390: unlike its siblings, a missing or null room returns 0xffffffff.
unsigned int BaseDB::CreateAmbientScript(AmbientScriptProperties const& props, unsigned int recordFilter)
{
    std::map<unsigned int, RoomEntry*>::iterator it = m_LocationMap.find(props.m_RoomID);
    if (it == m_LocationMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %u is invalid\n", g_BaseDBFile, 0x66d, props.m_RoomID);
        return 0xffffffff;
    }
    RoomEntry* const room = it->second;
    if (room == nullptr)
        return 0xffffffff;
    unsigned int const handle = room->CreateAmbientScript(props, recordFilter);
    m_AmbientScriptMap.insert(std::map<unsigned int, RoomEntry*>::value_type(handle, room));
    return handle;
}

// FUN_06d15510: as DestroyBehavior.
void BaseDB::DestroyAmbientScript(unsigned long handle)
{
    unsigned int const key = (unsigned int)handle;
    std::map<unsigned int, RoomEntry*>::iterator it = m_AmbientScriptMap.find(key);
    if (it == m_AmbientScriptMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find ambient script %u\n", g_BaseDBFile, 0x84a, key);
    }
    else if (it->second != nullptr)
    {
        it->second->m_AmbientScripts.Remove(key);
        g_AmbientScriptHandles.Set(key, false);
    }
    it = m_AmbientScriptMap.find(key);
    if (it == m_AmbientScriptMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find ambient script %u\n", g_BaseDBFile, 0x863, key);
        return;
    }
    m_AmbientScriptMap.erase(it);
}
