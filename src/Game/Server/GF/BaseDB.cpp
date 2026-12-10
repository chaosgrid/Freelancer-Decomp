// The server's runtime base and room database (BaseDB): the records for each base's NPC
// characters and their behaviours, ambient scripts, mission-vendor offers and news broadcasts,
// and the sessions that asked for a base's or room's info. Changing a record pushes the change
// to every session that passes its filter. The pub::GF exports create and destroy the records.
//
// See src/Game/Server/GF/BaseDB.h for the object model.
//
// Retail: Server.dll, Server\gf\BaseDB.cpp.

#include "BaseDB.h"
#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Server/PlayerData.h"
#include "Common/Reputation.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "RPC/IClient.h"
#include "DACOM/DACOM.h"
#include "../ServerInternal.h"
#include <cstring>
#include <stdexcept>

// Helpers local to this file.
namespace
{
    char const* const g_BaseDBFile = "E:\\FL\\Scratch\\Source\\Server\\gf\\BaseDB.cpp";

    // The five handle pools (see HandlePool), zero-filled as static storage.
    HandlePool g_CharacterHandles;
    HandlePool g_BehaviorHandles;
    HandlePool g_AmbientScriptHandles;
    HandlePool g_MissionVendorHandles;
    HandlePool g_NewsHandles;

    // Throws std::out_of_range("invalid bitset<N> position"), as std::bitset<4096>
    // does for a bad position. It never returns.
    // Retail: 0x06d15f90
    void ThrowBitsetPosition()
    {
        throw std::out_of_range("invalid bitset<N> position");
    }

} // namespace

// ============================================================================
// SessionList
// ============================================================================

// See SessionList::Free in BaseDB.h.
// Retail: 0x06ce57a0
void SessionList::Free()
{
    // Every payload is deleted and its slot nulled.
    MetaNode<unsigned int>* node = nullptr;
    while (m_List.Traverse(node, true))
    {
        delete node->Data;
        node->Data = nullptr;
    }
    m_List.Free();
}

// Retail: 0x06d11670
bool SessionList::Contains(unsigned int sessionID) const
{
    MetaNode<unsigned int>* node = m_List.GetHead();
    while (node != nullptr)
    {
        if (*node->Data == sessionID)
            break;
        node = node->Next;
    }
    return node != nullptr;
}

// Retail: 0x06d116b0
void SessionList::Add(unsigned int sessionID)
{
    if (Contains(sessionID))
        return;
    unsigned int* payload = new unsigned int;
    *payload = sessionID;
    m_List.Append(payload);
}

// The payload is deleted before the node is unlinked.
// Retail: 0x06d11720
void SessionList::Remove(unsigned int sessionID)
{
    MetaNode<unsigned int>* node = m_List.GetHead();
    while (node != nullptr)
    {
        if (*node->Data == sessionID)
            break;
        node = node->Next;
    }
    if (node == nullptr)
        return;
    delete node->Data;
    m_List.Remove(node);
}

// ============================================================================
// Record sends. The client interface is called through with no null test in all
// ten.
// ============================================================================

// Retail: 0x06d118c0
void CCharacterRecord::SendUpdate(unsigned int sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    m_Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateChar(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// Retail: 0x06d11910
void CCharacterRecord::SendDestroy(unsigned int sessionID)
{
    g_ClientInterface->SendServerGFDestroyCharacter(sessionID, m_Props.RoomID, m_Props.GetKey());
}

// Retail: 0x06d11950
void CBehaviorRecord::SendUpdate(unsigned int sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    m_Props.Marshal(&buf);
    g_ClientInterface->SendServerGFScriptBehavior(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// Retail: 0x06d119a0
void CBehaviorRecord::SendDestroy(unsigned int sessionID)
{
    g_ClientInterface->SendServerGFDestroyScriptBehavior(sessionID, m_Props.LocationID, (unsigned int)m_Props.BehaviorID);
}

// Retail: 0x06d119d0
void CAmbientScriptRecord::SendUpdate(unsigned int sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    m_Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateAmbientScript(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// Retail: 0x06d11a20
void CAmbientScriptRecord::SendDestroy(unsigned int sessionID)
{
    g_ClientInterface->SendServerGFDestroyAmbientScript(sessionID, m_Props.RoomID, (unsigned int)m_Props.GetKey());
}

// Retail: 0x06d11a50
void CMissionComputerRecord::SendUpdate(unsigned int sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    m_Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateMissionComputer(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// Retail: 0x06d11aa0
void CMissionComputerRecord::SendDestroy(unsigned int sessionID)
{
    g_ClientInterface->SendServerGFDestroyMissionComputer(sessionID, m_Props.BaseID, (unsigned int)m_Props.GetKey());
}

// Retail: 0x06d11ad0
void CNewsBroadcastRecord::SendUpdate(unsigned int sessionID)
{
    MarshalBuffer buf;
    buf.UseDefault();
    m_Props.Marshal(&buf);
    g_ClientInterface->SendServerGFUpdateNewsBroadcast(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// Retail: 0x06d11b20
void CNewsBroadcastRecord::SendDestroy(unsigned int sessionID)
{
    g_ClientInterface->SendServerGFDestroyNewsBroadcast(sessionID, m_Props.BaseID, (unsigned int)m_Props.GetKey());
}

// Retail: 0x06d167a0
void AmbientScriptList::SendAll(unsigned int sessionID, unsigned int roomID)
{
    MetaNode<CAmbientScriptRecord>* node = nullptr;
    while (GetRecords().Traverse(node, true))
    {
        CAmbientScriptRecord* record = node->Data;
        if (CBroadcastRecord::SessionPasses(sessionID, record->GetFilter()))
            record->SendUpdate(sessionID);
    }
    g_ClientInterface->SendServerGFCompleteAmbientScriptList(sessionID, roomID);
}

// ============================================================================
// HandlePool
// ============================================================================

// Retail: 0x06d15d80
void HandlePool::Set(unsigned int position, bool value)
{
    if (position > 0xfff)
        ThrowBitsetPosition();
    if (value)
        m_Bits[position >> 5] |= 1u << (position & 0x1f);
    else
        m_Bits[position >> 5] &= ~(1u << (position & 0x1f));
}

// Returns the handle (bit + 1), or -1 when the pool is full. The range
// throw is unreachable after a wrap.
// Retail: 0x06d15720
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

// The scan of Allocate for the four other pools, but the handle is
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

// Retail: 0x06d11b70
RoomEntry::RoomEntry()
{
    Init();
}

// Retail: 0x06d11c20
RoomEntry::~RoomEntry()
{
    Characters.Clear();
    Behaviors.Clear();
    AmbientScripts.Clear();
    Sessions.Free();
    Init();
}

// The original then calls an empty member function of the session list; nothing here
// stands for it.
// Retail: 0x06d11ec0
void RoomEntry::Init()
{
    BaseID = 0;
    RoomID = 0;
    Data = nullptr;
    Characters.Sessions = &Sessions;
    Behaviors.Sessions = &Sessions;
    AmbientScripts.Sessions = &Sessions;
}

// The player's own character record for this room.
// Retail: 0x06d11ee0
void RoomEntry::Enter(unsigned int sessionID)
{
    int const handle = g_CharacterHandles.Allocate();
    CCharacterRecord* record = new CCharacterRecord();
    record->GetProps().Key = (unsigned int)handle;
    record->GetProps().SessionID = sessionID;
    record->GetProps().RoomID = RoomID;
    record->GetProps().NameIDs = 0;
    record->GetProps().FactionID = 0xffffffff;
    PlayerData& slot = g_Players[sessionID];
    MallocWstrcpy(&record->GetProps().NameWide, slot.GetCharacterName());

    // A local copy of the player's BaseCostume, then the four part ids, the accessory count
    // and the first AccessoryCount accessories, not the whole struct.
    Costume const source = slot.BaseCostume;
    record->GetProps().Cost.PartIDs[0] = source.PartIDs[0];
    record->GetProps().Cost.PartIDs[1] = source.PartIDs[1];
    record->GetProps().Cost.PartIDs[2] = source.PartIDs[2];
    record->GetProps().Cost.PartIDs[3] = source.PartIDs[3];
    record->GetProps().Cost.AccessoryCount = source.AccessoryCount;
    for (int index = 0; index < (int)record->GetProps().Cost.AccessoryCount; ++index)
        record->GetProps().Cost.AccessoryIDs[index] = source.AccessoryIDs[index];

    MallocStrcpy(&record->GetProps().Script, "scripts\\extras\\player_fidget.thn");
    record->GetProps().BehaviorID = 0xffffffff;
    record->GetProps().VoiceID = CreateID(slot.Voice);
    record->GetProps().NameAnsi = nullptr;
    record->GetProps().CharType = SETPOINT_CHAR_PC;
    record->GetProps().Posture = SETPOINT_POSTURE_STAND;
    // Sent to every session of the room that the filter admits.
    Characters.Add(record, 0);
}

// Retail: 0x06d120b0
int RoomEntry::CreateCharacter(CharacterProperties const& props, unsigned int recordFilter)
{
    int const handle = g_CharacterHandles.Allocate();
    CCharacterRecord* record = new CCharacterRecord();
    record->SetProps(props);
    record->GetProps().Key = (unsigned int)handle;

    // The placement the properties name (NameAnsi) is looked up by name in the room's
    // character placements; its Posture goes to the record's Posture. A miss leaves the
    // index at -1 and placements[-1] is read regardless, as in the original; no name at all
    // keeps the posture at -1.
    unsigned int posture = 0xffffffff;
    char const* const placementName = props.NameAnsi;
    if (placementName != nullptr)
    {
        int found = -1;
        int index = 0;
        for (;;)
        {
            // Re-read each pass.
            int const count = (int)Data->CharacterPlacements.size();
            if (index >= count)
                break;
            char const* const name = Data->CharacterPlacements.data()[index]->Name;
            if (name != nullptr && _stricmp(name, placementName) == 0)
            {
                found = index;
                break;
            }
            ++index;
        }
        CharPlaceInfo const* const placement = Data->CharacterPlacements.data()[found];
        char const* const foundName = placement->Name;
        posture = (unsigned int)placement->Posture;

        // A walk over the room's characters for one on the same placement that the filter
        // admits. Nothing reads the result.
        MetaNode<CCharacterRecord>* node = nullptr;
        while (Characters.GetRecords().Traverse(node, true))
        {
            CCharacterRecord const* const other = node->Data;
            if (other->GetProps().NameAnsi == nullptr || foundName == nullptr)
                continue;
            if (_stricmp(other->GetProps().NameAnsi, foundName) != 0)
                continue;
            if (recordFilter == 0 || other->GetFilter() == 0 || other->GetFilter() == recordFilter)
                break;
        }
    }

    record->GetProps().CharType = SETPOINT_CHAR_NPC;
    record->GetProps().Posture = posture;
    Characters.Add(record, recordFilter);
    return handle;
}

// Retail: 0x06d122f0
unsigned int RoomEntry::CreateBehavior(ScriptBehavior const& props, unsigned int recordFilter)
{
    unsigned int const handle = g_BehaviorHandles.AllocateIndex();
    CBehaviorRecord* record = new CBehaviorRecord();
    record->SetProps(props);
    record->GetProps().BehaviorID = (int)handle;
    Behaviors.Add(record, recordFilter);
    return handle;
}

// CreateBehavior's twin on the ambient-script pool and list.
// Retail: 0x06d12520
unsigned int RoomEntry::CreateAmbientScript(AmbientScriptProperties const& props, unsigned int recordFilter)
{
    unsigned int const handle = g_AmbientScriptHandles.AllocateIndex();
    CAmbientScriptRecord* record = new CAmbientScriptRecord();
    record->SetProps(props);
    record->GetProps().Key = (int)handle;
    AmbientScripts.Add(record, recordFilter);
    return handle;
}

// The name of placement `index` (read unchecked), then the
// first character on that placement whose filter admits sessionFilter -- its key, else 0.
// Retail: 0x06d127d0
unsigned int RoomEntry::GetCharacterOnPlacement(unsigned int sessionFilter, int placementIndex) const
{
    char const* const placementName = Data->CharacterPlacements.data()[placementIndex]->Name;
    MetaNode<CCharacterRecord>* node = nullptr;
    while (Characters.GetRecords().Traverse(node, true))
    {
        CCharacterRecord const* const record = node->Data;
        if (record->GetProps().NameAnsi == nullptr || placementName == nullptr)
            continue;
        if (_stricmp(record->GetProps().NameAnsi, placementName) != 0)
            continue;
        if (sessionFilter == 0 || record->GetFilter() == 0 || record->GetFilter() == sessionFilter)
            return record->GetProps().GetKey();
    }
    return 0;
}

// ============================================================================
// BaseEntry
// ============================================================================

// Retail: 0x06d12860
BaseEntry::BaseEntry()
{
    Init();
}

// Retail: 0x06d12900
BaseEntry::~BaseEntry()
{
    delete[] Rooms;
    MissionVendors.Clear();
    NewsBroadcasts.Clear();
    Sessions.Free();
    Init();
}

// With the same empty call RoomEntry::Init has.
// Retail: 0x06d12b10
void BaseEntry::Init()
{
    BaseID = 0;
    Data = nullptr;
    Rooms = nullptr;
    NumRooms = 0;
    MissionVendors.Sessions = &Sessions;
    NewsBroadcasts.Sessions = &Sessions;
}

// No test of the allocation.
// Retail: 0x06d12b30
void BaseEntry::Load(BaseData* source)
{
    Data = source;
    BaseID = source->BaseID;
    NumRooms = (int)source->Rooms.size();
    Rooms = new RoomEntry[NumRooms];
    int index = 0;
    for (std::list<RoomData*>::iterator it = source->Rooms.begin(); it != source->Rooms.end(); ++it, ++index)
    {
        RoomData* const room = *it;
        Rooms[index].SetLocation(room->BaseID, room->RoomID, room);
    }
}

// A base with no default start room FDUMPs and carries on. Room by room,
// the first behaviour record with a non-zero StartRoomLocationID overrides it.
// Retail: 0x06d12be0
void BaseEntry::SendStartRoom(unsigned int sessionID)
{
    unsigned int const defaultRoom = Data->StartRoomID;
    if (defaultRoom == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: No start room in base %u\n", g_BaseDBFile, 0x454, Data->BaseID);
    }

    unsigned int startRoom = defaultRoom;
    for (int index = 0; index < NumRooms; ++index)
    {
        MetaNode<CBehaviorRecord>* node = Rooms[index].Behaviors.GetRecords().GetHead();
        while (node != nullptr && node->Data->GetProps().StartRoomLocationID == 0)
            node = node->Next;
        if (node != nullptr)
        {
            startRoom = node->Data->GetProps().StartRoomLocationID;
            break;
        }
    }

    g_ClientInterface->SendServerSetStartRoom(sessionID, BaseID, startRoom);
}

// RoomEntry::CreateBehavior's twin on the mission-vendor pool and list.
// Retail: 0x06d13070
unsigned int BaseEntry::CreateMissionVendor(MissionVendorProperties const& props, unsigned int recordFilter)
{
    unsigned int const handle = g_MissionVendorHandles.AllocateIndex();
    CMissionComputerRecord* record = new CMissionComputerRecord();
    record->SetProps(props);
    record->GetProps().Key = (int)handle;
    MissionVendors.Add(record, recordFilter);
    return handle;
}

// Retail: 0x06d13270
void BaseEntry::MissionVendorAcceptance(unsigned long handle, bool accepted, FmtStr const& reason,
                                           unsigned int sessionID)
{
    MissionVendorAcceptanceInfo acceptance;
    acceptance.Key = (int)handle;
    acceptance.TargetID = BaseID;
    acceptance.Accepted = accepted;
    acceptance.Reason = reason;
    MarshalBuffer buf;
    buf.UseDefault();
    acceptance.Marshal(&buf);
    g_ClientInterface->SendServerGFMissionVendorAcceptance(sessionID, buf.GetBuffer(), (unsigned int)buf.GetNumWritten());
}

// The news-broadcast twin of CreateMissionVendor.
// Retail: 0x06d13350
unsigned int BaseEntry::CreateNewsBroadcast(NewsBroadcastProperties const& props, unsigned int recordFilter)
{
    unsigned int const handle = g_NewsHandles.AllocateIndex();
    CNewsBroadcastRecord* record = new CNewsBroadcastRecord();
    record->SetProps(props);
    record->GetProps().Key = (int)handle;
    NewsBroadcasts.Add(record, recordFilter);
    return handle;
}

// ============================================================================
// BaseDB
// ============================================================================

// Variables local to this file.
namespace
{
    // The one BaseDB, built at static initialization and destroyed at exit.
    BaseDB g_BaseDB;
} // namespace

// Retail: 0x06d15650
BaseDB* GetBaseDB()
{
    return &g_BaseDB;
}

// Retail: 0x06d18840
void Server_SubsystemInit()
{
    GetBaseDB()->Init();
}

// Retail: 0x06d18850
void Server_SubsystemShutdown()
{
    GetBaseDB()->Shutdown();
}

// Retail: 0x06d18860
void Server_SubsystemUpdate(float deltaTime)
{
    GetBaseDB()->Update(deltaTime);
}

// Retail: 0x06d13550
BaseDB::BaseDB()
    : m_Bases(nullptr)
    , m_NumBases(0)
{
}

// Retail: 0x06d13960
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

// No latch, no null test of the list, no clearing beforehand.
// Retail: 0x06d13cc0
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
        m_BaseMap.insert(std::map<unsigned int, BaseEntry*>::value_type(base->BaseID, base));
        for (int roomIndex = 0; roomIndex < base->NumRooms; ++roomIndex)
        {
            RoomEntry* const room = &base->Rooms[roomIndex];
            m_LocationMap.insert(std::map<unsigned int, RoomEntry*>::value_type(room->RoomID, room));
        }
    }
}

// Retail: 0x06d13bf0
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

// The float is never read. For every base with a subscriber, every room with a
// subscriber re-broadcasts its dirty records; then, when the base still has a subscriber
// (re-tested), its dirty mission-vendor and news records.
// Retail: 0x06d13ef0
void BaseDB::Update(float deltaTime)
{
    (void)deltaTime;
    for (int baseIndex = 0; baseIndex < m_NumBases; ++baseIndex)
    {
        BaseEntry* const base = &m_Bases[baseIndex];
        if (base->Sessions.empty())
            continue;

        for (int roomIndex = 0; roomIndex < base->NumRooms; ++roomIndex)
        {
            RoomEntry* const room = &base->Rooms[roomIndex];
            if (room->Sessions.empty())
                continue;

            MetaNode<CCharacterRecord>* character = nullptr;
            while (room->Characters.GetRecords().Traverse(character, true))
            {
                CCharacterRecord* const record = character->Data;
                if (!record->Dirty)
                    continue;
                room->Characters.Broadcast(record);
                record->Dirty = false;
            }

            MetaNode<CBehaviorRecord>* behavior = nullptr;
            while (room->Behaviors.GetRecords().Traverse(behavior, true))
            {
                CBehaviorRecord* const record = behavior->Data;
                if (record->Dirty)
                {
                    room->Behaviors.Broadcast(record);
                    record->Dirty = false;
                }
            }

            MetaNode<CAmbientScriptRecord>* ambient = nullptr;
            while (room->AmbientScripts.GetRecords().Traverse(ambient, true))
            {
                CAmbientScriptRecord* const record = ambient->Data;
                if (record->Dirty)
                {
                    room->AmbientScripts.Broadcast(record);
                    record->Dirty = false;
                }
            }
        }

        if (base->Sessions.empty())
            continue;

        MetaNode<CMissionComputerRecord>* offer = nullptr;
        while (base->MissionVendors.GetRecords().Traverse(offer, true))
        {
            CMissionComputerRecord* const record = offer->Data;
            if (!record->Dirty)
                continue;
            base->MissionVendors.Broadcast(record);
            record->Dirty = false;
        }

        MetaNode<CNewsBroadcastRecord>* news = nullptr;
        while (base->NewsBroadcasts.GetRecords().Traverse(news, true))
        {
            CNewsBroadcastRecord* const record = news->Data;
            if (!record->Dirty)
                continue;
            base->NewsBroadcasts.Broadcast(record);
            record->Dirty = false;
        }
    }
}

// Retail: 0x06d140f0
BaseEntry* BaseDB::FindBase(unsigned int id)
{
    std::map<unsigned int, BaseEntry*>::iterator it = m_BaseMap.find(id);
    if (it != m_BaseMap.end())
        return it->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Base %u is invalid\n", g_BaseDBFile, 0x659, id);
    return nullptr;
}

// Retail: 0x06d14170
RoomEntry* BaseDB::FindLocation(unsigned int id)
{
    std::map<unsigned int, RoomEntry*>::iterator it = m_LocationMap.find(id);
    if (it != m_LocationMap.end())
        return it->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %u is invalid\n", g_BaseDBFile, 0x66d, id);
    return nullptr;
}

// Called from IServerImpl::BaseEnter: RoomData::Load on every room. sessionID is never
// read.
// Retail: 0x06d14230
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
    for (int index = 0; index < base->NumRooms; ++index)
    {
        // The element address is tested, as in the original.
        RoomEntry* const room = &base->Rooms[index];
        if (room != nullptr)
            room->Data->Load();
    }
}

// LoadBase with RoomData::Unload. sessionID is never read.
// Retail: 0x06d142c0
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
    for (int index = 0; index < base->NumRooms; ++index)
    {
        // The element address is tested, as in the original.
        RoomEntry* const room = &base->Rooms[index];
        if (room != nullptr)
            room->Data->Unload();
    }
}

// Retail: 0x06d14350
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

// Removes the session's own character record from the room, then clears
// pool bit (handle - 1) whether or not the record was found. m_CharacterMap is not touched.
// Retail: 0x06d143e0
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
    while (room->Characters.GetRecords().Traverse(node, true))
    {
        if (node->Data->GetProps().SessionID == sessionID)
        {
            handle = node->Data->GetProps().GetKey();
            break;
        }
    }
    if ((handle & FLIDMaker::ID_VALUE_MASK) == 0)
        return;

    node = nullptr;
    while (room->Characters.GetRecords().Traverse(node, true))
    {
        CCharacterRecord* const record = node->Data;
        if (!record->Matches(handle))
            continue;
        MetaNode<unsigned int>* session = nullptr;
        while (room->Characters.Sessions->Traverse(session, true))
        {
            unsigned int const sid = *session->Data;
            if (CBroadcastRecord::SessionPasses(sid, record->GetFilter()))
                record->SendDestroy(sid);
        }
        delete record;
        room->Characters.RemoveNode(node);
        break;
    }
    g_CharacterHandles.Set(handle - 1, false);
}

// !full unsubscribes; a new subscriber gets the start room, the offers and the news,
// each list closed by its end-of-list message.
// Retail: 0x06d14570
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
        base->Sessions.Remove(sessionID);
        return;
    }
    if (base->Sessions.Contains(sessionID))
        return;
    base->Sessions.Add(sessionID);
    base->SendStartRoom(sessionID);

    unsigned int const baseID = base->BaseID;
    MetaNode<CMissionComputerRecord>* offer = nullptr;
    while (base->MissionVendors.GetRecords().Traverse(offer, true))
    {
        if (CBroadcastRecord::SessionPasses(sessionID, offer->Data->GetFilter()))
            offer->Data->SendUpdate(sessionID);
    }
    g_ClientInterface->SendServerGFCompleteMissionComputerList(sessionID, baseID);

    MetaNode<CNewsBroadcastRecord>* news = nullptr;
    while (base->NewsBroadcasts.GetRecords().Traverse(news, true))
    {
        if (CBroadcastRecord::SessionPasses(sessionID, news->Data->GetFilter()))
            news->Data->SendUpdate(sessionID);
    }
    g_ClientInterface->SendServerGFCompleteNewsBroadcastList(sessionID, baseID);
}

// The room twin of BaseInfo: characters, behaviours and ambient scripts.
// Retail: 0x06d146e0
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
        room->Sessions.Remove(sessionID);
        return;
    }
    if (room->Sessions.Contains(sessionID))
        return;
    room->Sessions.Add(sessionID);

    MetaNode<CCharacterRecord>* character = nullptr;
    while (room->Characters.GetRecords().Traverse(character, true))
    {
        if (CBroadcastRecord::SessionPasses(sessionID, character->Data->GetFilter()))
            character->Data->SendUpdate(sessionID);
    }
    g_ClientInterface->SendServerGFCompleteCharList(sessionID, room->RoomID);

    MetaNode<CBehaviorRecord>* behavior = nullptr;
    while (room->Behaviors.GetRecords().Traverse(behavior, true))
    {
        if (CBroadcastRecord::SessionPasses(sessionID, behavior->Data->GetFilter()))
            behavior->Data->SendUpdate(sessionID);
    }
    g_ClientInterface->SendServerGFCompleteScriptBehaviorList(sessionID, room->RoomID);

    room->SendAmbientScripts(sessionID);
}

// A missing room FDUMPs and goes on with a null room, which is then called
// through, as in the original.
// Retail: 0x06d14870
int BaseDB::CreateCharacter(CharacterProperties const& props, unsigned int recordFilter)
{
    RoomEntry* room = nullptr;
    std::map<unsigned int, RoomEntry*>::iterator it = m_LocationMap.find(props.RoomID);
    if (it != m_LocationMap.end())
        room = it->second;
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %u is invalid\n", g_BaseDBFile, 0x66d, props.RoomID);
    int const handle = room->CreateCharacter(props, recordFilter);
    m_CharacterMap.insert(std::map<unsigned int, RoomEntry*>::value_type((unsigned int)handle, room));
    return handle;
}

// A miss FDUMPs and goes on; then the map is searched again for the erase
// (a second FDUMP on a miss).
// Retail: 0x06d149c0
void BaseDB::DestroyCharacter(unsigned int handle)
{
    std::map<unsigned int, RoomEntry*>::iterator it = m_CharacterMap.find(handle);
    if (it == m_CharacterMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find npc character %u\n", g_BaseDBFile, 0x720, handle);
    }
    else if (it->second != nullptr)
    {
        it->second->Characters.Remove(handle);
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

// The record lookup may yield null; it is written through regardless, as in the original.
// Retail: 0x06d14ac0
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
    while (room->Characters.GetRecords().Traverse(node, true))
    {
        if (node->Data->Matches(handle))
        {
            record = node->Data;
            break;
        }
    }
    record->GetProps().BehaviorID = (unsigned int)behavior;
    record->Dirty = true;
}

// CreateCharacter for behaviours.
// Retail: 0x06d14b70
unsigned int BaseDB::CreateBehavior(ScriptBehavior const& props, unsigned int recordFilter)
{
    RoomEntry* room = nullptr;
    std::map<unsigned int, RoomEntry*>::iterator it = m_LocationMap.find(props.LocationID);
    if (it != m_LocationMap.end())
        room = it->second;
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %u is invalid\n", g_BaseDBFile, 0x66d, props.LocationID);
    unsigned int const handle = room->CreateBehavior(props, recordFilter);
    m_BehaviorMap.insert(std::map<unsigned int, RoomEntry*>::value_type(handle, room));
    return handle;
}

// DestroyCharacter for behaviours; the pool bit is the handle itself.
// Retail: 0x06d14cc0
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
        it->second->Behaviors.Remove(key);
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

// A missing base is passed on as null.
// Retail: 0x06d14dc0
unsigned int BaseDB::CreateMissionVendor(MissionVendorProperties const& props, unsigned int recordFilter)
{
    BaseEntry* base = nullptr;
    std::map<unsigned int, BaseEntry*>::iterator it = m_BaseMap.find(props.BaseID);
    if (it != m_BaseMap.end())
        base = it->second;
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Base %u is invalid\n", g_BaseDBFile, 0x659, props.BaseID);
    unsigned int const handle = base->CreateMissionVendor(props, recordFilter);
    m_MissionVendorMap.insert(std::map<unsigned int, BaseEntry*>::value_type(handle, base));
    return handle;
}

// As DestroyBehavior.
// Retail: 0x06d14f10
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
        it->second->MissionVendors.Remove(key);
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

// A missing base FDUMPs and goes on with a null base, whose list is then
// read, as in the original.
// Retail: 0x06d15010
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
    while (base->MissionVendors.GetRecords().Traverse(node, true))
    {
        unsigned int const recordFilter = node->Data->GetFilter();
        if (sessionFilter == 0 || recordFilter == 0 || recordFilter == sessionFilter)
            ++count;
    }
    return count;
}

// Retail: 0x06d150a0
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

// As CreateMissionVendor.
// Retail: 0x06d15140
unsigned int BaseDB::CreateNewsBroadcast(NewsBroadcastProperties const& props, unsigned int recordFilter)
{
    BaseEntry* base = nullptr;
    std::map<unsigned int, BaseEntry*>::iterator it = m_BaseMap.find(props.BaseID);
    if (it != m_BaseMap.end())
        base = it->second;
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Base %u is invalid\n", g_BaseDBFile, 0x659, props.BaseID);
    unsigned int const handle = base->CreateNewsBroadcast(props, recordFilter);
    m_NewsMap.insert(std::map<unsigned int, BaseEntry*>::value_type(handle, base));
    return handle;
}

// As DestroyBehavior.
// Retail: 0x06d15290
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
        it->second->NewsBroadcasts.Remove(key);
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

// Unlike its siblings, a missing or null room returns 0xffffffff.
// Retail: 0x06d15390
unsigned int BaseDB::CreateAmbientScript(AmbientScriptProperties const& props, unsigned int recordFilter)
{
    std::map<unsigned int, RoomEntry*>::iterator it = m_LocationMap.find(props.RoomID);
    if (it == m_LocationMap.end())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Location %u is invalid\n", g_BaseDBFile, 0x66d, props.RoomID);
        return 0xffffffff;
    }
    RoomEntry* const room = it->second;
    if (room == nullptr)
        return 0xffffffff;
    unsigned int const handle = room->CreateAmbientScript(props, recordFilter);
    m_AmbientScriptMap.insert(std::map<unsigned int, RoomEntry*>::value_type(handle, room));
    return handle;
}

// As DestroyBehavior.
// Retail: 0x06d15510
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
        it->second->AmbientScripts.Remove(key);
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
