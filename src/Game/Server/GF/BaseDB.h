// BaseDB: Server.dll's runtime base and room database, the game-framework records of every base
// and room and the sessions subscribed to them.
//
// One static BaseDB; every live record (NPC characters, their script behaviours, ambient scripts,
// mission-vendor offers, news broadcasts) is a heap CBroadcastRecord in a per-room or per-base
// list, and a change to a record is pushed to every session in the list that passes the
// record's session filter. The record classes keep the original names (see their `retail:`
// notes); BaseEntry, RoomEntry, RecordList, SessionList and HandlePool are names given here.
// Implemented in src/Game/Server/GF/BaseDB.cpp.
//
// Retail: Server.dll, Server\gf\BaseDB.cpp.

#pragma once

#include "Common/MetaList.h"
#include "Common/BaseData.h"
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"
#include <map>

class BaseData;
class RoomData;
struct FmtStr;

// ----------------------------------------------------------------------------
// SessionList -- the ids of the sessions subscribed to a base or a room, each
// a heap-allocated unsigned int the list owns. It holds a CMetaList instead of
// deriving from one, so the payloads are freed outside the list's virtual
// destructor; RecordList<T> below has the same shape.
// ----------------------------------------------------------------------------
class SessionList
{
public:
    // An empty list that deletes its nodes instead of pooling them.
    SessionList()
        : m_List(false)
    {
    }

    // Free(), then the list member's own destructor.
    ~SessionList() { Free(); }

    // The room and base destructors call it before the member destructor runs.
    // Deletes every payload and nulls its slot, then pools or deletes every node
    // and empties the list.
    void Free();

    // Whether a node's payload equals sessionID; payloads are dereferenced with
    // no null test.
    bool Contains(unsigned int sessionID) const;

    // Appends a new heap payload unless the id is already in the list.
    void Add(unsigned int sessionID);

    // Find, delete the payload, unlink, pool-or-delete the node.
    void Remove(unsigned int sessionID);

    // The list has no node.
    bool empty() const { return m_List.GetHead() == nullptr; }

    // The record lists walk the sessions through their SessionList pointer.
    bool Traverse(MetaNode<unsigned int>*& node, bool forward) const
    {
        return m_List.Traverse(node, forward);
    }

private:
    CMetaList<unsigned int> m_List;

    SessionList(SessionList const&) = delete;
    SessionList& operator=(SessionList const&) = delete;
};

// ----------------------------------------------------------------------------
// CBroadcastRecord -- the abstract base of every game-framework record.
// m_Filter is 0 for a record every session sees, else the one session the
// record is visible to; Dirty is set by the creators and by
// BaseDB::SetCharacterBehavior and cleared once a broadcast went out. Each
// derived record holds its Common.dll properties object. SendUpdate marshals
// the properties to a session, SendDestroy tells a session the record is gone
// (owner id and key), Matches compares the record's key.
// The destructors are not virtual: the record lists delete through the
// concrete type.
// ----------------------------------------------------------------------------
class CBroadcastRecord  // retail: BroadcastRecord
{
public:
    CBroadcastRecord()
        : m_Filter(0)
        , Dirty(false)
    {
    }

    virtual void SendUpdate(unsigned int sessionID) = 0;
    virtual void SendDestroy(unsigned int sessionID) = 0;
    virtual bool Matches(unsigned int const& key) const = 0;

    // Whether the record's filter admits the session; a zero session id or a
    // zero filter admits every pairing.
    static bool SessionPasses(unsigned int sessionID, unsigned int recordFilter)
    {
        return sessionID == 0 || recordFilter == 0 || recordFilter == sessionID;
    }

    unsigned int GetFilter() const { return m_Filter; }
    void SetFilter(unsigned int value) { m_Filter = value; }

protected:
    ~CBroadcastRecord() {}

private:
    unsigned int m_Filter;
public:
    bool Dirty;
};

// A character in a room: an NPC or a player.
class CCharacterRecord : public CBroadcastRecord  // retail: CharacterRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return m_Props.GetKey() == key; }

    CharacterProperties const& GetProps() const { return m_Props; }
    CharacterProperties& GetProps() { return m_Props; }
    void SetProps(CharacterProperties const& value) { m_Props = value; }

private:
    CharacterProperties m_Props;
};

// A character's script behaviour in a room.
class CBehaviorRecord : public CBroadcastRecord  // retail: BehaviorRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)m_Props.BehaviorID == key; }

    ScriptBehavior const& GetProps() const { return m_Props; }
    ScriptBehavior& GetProps() { return m_Props; }
    void SetProps(ScriptBehavior const& value) { m_Props = value; }

private:
    ScriptBehavior m_Props;
};

// An ambient script in a room.
class CAmbientScriptRecord : public CBroadcastRecord  // retail: AmbientScriptRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)m_Props.GetKey() == key; }

    AmbientScriptProperties const& GetProps() const { return m_Props; }
    AmbientScriptProperties& GetProps() { return m_Props; }
    void SetProps(AmbientScriptProperties const& value) { m_Props = value; }

private:
    AmbientScriptProperties m_Props;
};

// A mission-vendor offer at a base.
class CMissionComputerRecord : public CBroadcastRecord  // retail: MissionComputerRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)m_Props.GetKey() == key; }

    MissionVendorProperties const& GetProps() const { return m_Props; }
    MissionVendorProperties& GetProps() { return m_Props; }
    void SetProps(MissionVendorProperties const& value) { m_Props = value; }

private:
    MissionVendorProperties m_Props;
};

// A news broadcast at a base.
class CNewsBroadcastRecord : public CBroadcastRecord  // retail: NewsBroadcastRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)m_Props.GetKey() == key; }

    NewsBroadcastProperties const& GetProps() const { return m_Props; }
    NewsBroadcastProperties& GetProps() { return m_Props; }
    void SetProps(NewsBroadcastProperties const& value) { m_Props = value; }

private:
    NewsBroadcastProperties m_Props;
};

// ----------------------------------------------------------------------------
// RecordList<T> -- a list of heap records of one kind and a pointer to the
// owning base's or room's session list, which the owner's Init() sets.
// ----------------------------------------------------------------------------
template <typename T>
class RecordList
{
public:
    RecordList()
        : Sessions(nullptr)
    {
    }

    // Clear(), then the list member's own destructor.
    ~RecordList() { Clear(); }

    // Deletes every record and nulls its slot, frees the nodes and clears
    // Sessions.
    void Clear()
    {
        MetaNode<T>* node = nullptr;
        while (m_Records.Traverse(node, true))
        {
            delete node->Data;
            node->Data = nullptr;
        }
        m_Records.Free();
        Sessions = nullptr;
    }

    // The first record whose Matches(key) answers true, else return; SendDestroy to every session
    // the record's filter admits; delete the record; unlink and pool-or-delete
    // the node.
    void Remove(unsigned int const& key)
    {
        MetaNode<T>* node = nullptr;
        for (;;)
        {
            if (!m_Records.Traverse(node, true))
                return;
            if (node->Data->Matches(key))
                break;
        }
        T* record = node->Data;
        MetaNode<unsigned int>* session = nullptr;
        while (Sessions->Traverse(session, true))
        {
            unsigned int const sessionID = *session->Data;
            if (CBroadcastRecord::SessionPasses(sessionID, record->GetFilter()))
                record->SendDestroy(sessionID);
        }
        delete record;
        m_Records.Remove(node);
    }

    // SendUpdate to every session the record's filter admits.
    void Broadcast(T* record) const
    {
        MetaNode<unsigned int>* session = nullptr;
        while (Sessions->Traverse(session, true))
        {
            unsigned int const sessionID = *session->Data;
            if (CBroadcastRecord::SessionPasses(sessionID, record->GetFilter()))
                record->SendUpdate(sessionID);
        }
    }

    // The common tail of the record creators (RoomEntry::CreateCharacter, the four creators
    // that use HandlePool::AllocateIndex, the player character of RoomEntry::Enter): the record
    // takes the filter and is appended, dirty while it is sent to every session the filter admits.
    void Add(T* record, unsigned int recordFilter)
    {
        record->SetFilter(recordFilter);
        record->Dirty = true;
        m_Records.Append(record);
        Broadcast(record);
        record->Dirty = false;
    }

    // Unlinks the node from the record list and pools or deletes it (the record is not deleted).
    void RemoveNode(MetaNode<T>*& node) { m_Records.Remove(node); }

    CMetaList<T> const& GetRecords() const { return m_Records; }

    SessionList* Sessions;
private:
    CMetaList<T> m_Records;


    RecordList(RecordList const&) = delete;
    RecordList& operator=(RecordList const&) = delete;
};

// The ambient-script list has one member of its own.
class AmbientScriptList : public RecordList<CAmbientScriptRecord>
{
public:
    // SendUpdate of every record the session passes, then the end of the
    // room's ambient-script list.
    void SendAll(unsigned int sessionID, unsigned int roomID);
};

// ----------------------------------------------------------------------------
// HandlePool -- a 4096-bit set of the handles in use and the last allocated
// position. There are five, one per record kind (NPC characters, script
// behaviours, ambient scripts, mission vendors, news broadcasts).
// ----------------------------------------------------------------------------
class HandlePool
{
public:
    bool Test(unsigned int position) const
    {
        return (m_Bits[position >> 5] & (1u << (position & 0x1f))) != 0;
    }

    // An out-of-range position throws std::out_of_range.
    void Set(unsigned int position, bool value);

    // The NPC pool's scan: returns the bit index + 1, or -1 when every bit is
    // taken.
    int Allocate();

    // The same scan for the four other pools, returning the bit index itself,
    // or 0xffffffff when every bit is taken.
    unsigned int AllocateIndex();

private:
    unsigned int m_Bits[0x80];
    unsigned int m_Last;
};

// ----------------------------------------------------------------------------
// RoomEntry -- one per room of a base.
// ----------------------------------------------------------------------------
class RoomEntry
{
public:
    // Members, then Init().
    RoomEntry();
    ~RoomEntry();

    void Init();

    // The entering player's own character record.
    void Enter(unsigned int sessionID);

    // An NPC character; returns its handle.
    int CreateCharacter(CharacterProperties const& props, unsigned int recordFilter);
    unsigned int CreateBehavior(ScriptBehavior const& props, unsigned int recordFilter);
    unsigned int CreateAmbientScript(AmbientScriptProperties const& props, unsigned int recordFilter);

    unsigned int GetCharacterOnPlacement(unsigned int sessionFilter, int placementIndex) const;

    // Stores the base id, the room id and the room's data (BaseEntry::Load).
    void SetLocation(unsigned int baseID, unsigned int roomID, RoomData* data)
    {
        BaseID = baseID;
        RoomID = roomID;
        Data = data;
    }
    // The ambient-script list sent to the session for this room.
    void SendAmbientScripts(unsigned int sessionID) { AmbientScripts.SendAll(sessionID, RoomID); }

    unsigned int BaseID;
    unsigned int RoomID;
    RoomData* Data;
    RecordList<CCharacterRecord> Characters;
    RecordList<CBehaviorRecord> Behaviors;
    AmbientScriptList AmbientScripts;
    SessionList Sessions;

private:
    RoomEntry(RoomEntry const&) = delete;
    RoomEntry& operator=(RoomEntry const&) = delete;
};

// ----------------------------------------------------------------------------
// BaseEntry -- one per base.
// ----------------------------------------------------------------------------
class BaseEntry
{
public:
    // Members, then Init().
    BaseEntry();
    ~BaseEntry();

    void Init();
    void Load(BaseData* source);

    // Sends the session the base id and its start room.
    void SendStartRoom(unsigned int sessionID);

    unsigned int CreateMissionVendor(MissionVendorProperties const& props, unsigned int recordFilter);
    void MissionVendorAcceptance(unsigned long handle, bool accepted, FmtStr const& reason,
                                   unsigned int sessionID);
    unsigned int CreateNewsBroadcast(NewsBroadcastProperties const& props, unsigned int recordFilter);

    unsigned int BaseID;
    BaseData* Data;
    RoomEntry* Rooms;                                 // new[] array of NumRooms entries
    int NumRooms;
    RecordList<CMissionComputerRecord> MissionVendors;
    RecordList<CNewsBroadcastRecord> NewsBroadcasts;
    SessionList Sessions;

private:
    BaseEntry(BaseEntry const&) = delete;
    BaseEntry& operator=(BaseEntry const&) = delete;
};

// ----------------------------------------------------------------------------
// BaseDB -- the one database of every base and room (GetBaseDB()).
// ----------------------------------------------------------------------------
class BaseDB
{
public:
    BaseDB();
    ~BaseDB();

    // From IServerImpl::Startup through Server_SubsystemInit.
    void Init();
    // From IServerImpl::Shutdown through Server_SubsystemShutdown.
    void Shutdown();
    // From IServerImpl::ElapseTime through Server_SubsystemUpdate.
    void Update(float deltaTime);

    // A miss FDUMPs and returns null.
    BaseEntry* FindBase(unsigned int id);
    RoomEntry* FindLocation(unsigned int id);

    // RoomData::Load / Unload of every room.
    void LoadBase(unsigned int sessionID, unsigned int id);
    void UnloadBase(unsigned int sessionID, unsigned int id);
    void EnterLocation(unsigned int sessionID, unsigned int id);
    void ExitLocation(unsigned int sessionID, unsigned int id);
    void BaseInfo(unsigned int sessionID, unsigned int id, bool full);
    void LocationInfo(unsigned int sessionID, unsigned int id, bool full);

    int CreateCharacter(CharacterProperties const& props, unsigned int recordFilter);
    void DestroyCharacter(unsigned int handle);
    void SetCharacterBehavior(unsigned int handle, unsigned long behavior);
    unsigned int CreateBehavior(ScriptBehavior const& props, unsigned int recordFilter);
    void DestroyBehavior(unsigned long handle);
    unsigned int CreateMissionVendor(MissionVendorProperties const& props, unsigned int recordFilter);
    void DestroyMissionVendor(unsigned long handle);
    int CountMissionVendors(unsigned int id, unsigned int sessionFilter);
    void MissionVendorAcceptance(unsigned long handle, bool accepted, FmtStr const& reason,
                                   unsigned int sessionID);
    unsigned int CreateNewsBroadcast(NewsBroadcastProperties const& props, unsigned int recordFilter);
    void DestroyNewsBroadcast(unsigned long handle);
    unsigned int CreateAmbientScript(AmbientScriptProperties const& props, unsigned int recordFilter);
    void DestroyAmbientScript(unsigned long handle);

private:
    BaseEntry* m_Bases;                                    // new[] array of m_NumBases entries
    int m_NumBases;
    std::map<unsigned int, BaseEntry*> m_BaseMap;          // base id -> base
    std::map<unsigned int, RoomEntry*> m_LocationMap;      // room id -> room
    std::map<unsigned int, RoomEntry*> m_CharacterMap;     // character handle -> room
    std::map<unsigned int, RoomEntry*> m_BehaviorMap;      // behaviour handle -> room
    std::map<unsigned int, BaseEntry*> m_MissionVendorMap; // offer handle -> base
    std::map<unsigned int, BaseEntry*> m_NewsMap;          // broadcast handle -> base
    std::map<unsigned int, RoomEntry*> m_AmbientScriptMap; // ambient handle -> room

    BaseDB(BaseDB const&) = delete;
    BaseDB& operator=(BaseDB const&) = delete;
};

// The one BaseDB.
BaseDB* GetBaseDB();

// The three IServerImpl forwarders to the BaseDB members. The original has no
// names for them; these are given here.
// BaseDB::Init, from IServerImpl::Startup.
void Server_SubsystemInit();
// BaseDB::Shutdown, from IServerImpl::Shutdown.
void Server_SubsystemShutdown();
// BaseDB::Update, from IServerImpl::ElapseTime with its own time argument.
void Server_SubsystemUpdate(float deltaTime);
