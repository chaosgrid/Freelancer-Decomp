// BaseDB: Server.dll's runtime base and room database, the game-framework records of every base
// and room and the sessions subscribed to them.
//
// One static BaseDB; every live record (NPC characters, their script behaviours, ambient scripts,
// mission-vendor offers, news broadcasts) is a heap BroadcastRecord in a per-room or per-base
// list, and a change to a record is pushed to every session in the list. The class names are
// retail's RTTI names where it has any; BaseEntry, RoomEntry, RecordList, SessionList and
// HandlePool are the port's. Implemented in src/Game/Server/GF/BaseDB.cpp.
//
// Retail: Server.dll, Server\gf\BaseDB.cpp.

#pragma once

#include "Common/MetaList.h" // MetaList<T>, OwnerList<T>
#include "Common/BaseData.h"
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"     // ScriptBehavior
#include <map>

class BaseData;
class RoomData;
struct FmtStr;

// ============================================================================
// gf/BaseDB.cpp -- Server.dll's runtime base / room database.
//
// Retail keeps one static BaseDB object at .data:DAT_06d8da70 (constructed by
// the __xc initializer FUN_06d15620 -> FUN_06d13550, destroyed through the
// atexit thunk FUN_06d15640 -> FUN_06d13960). FUN_06d15650 is the accessor:
// its whole body is `MOV EAX,0x06d8da70 / RET`.
//
// Every live game-framework record (NPC characters, their script behaviours,
// ambient scripts, mission-vendor offers, news broadcasts) is a heap
// BroadcastRecord in a per-room or per-base record list, and every session
// that asked for a base's / room's info is a payload in that base's / room's
// session list. Creating, changing or destroying a record pushes the change
// to every session in the list that passes the record's session filter.
//
// Class names come from Server.dll's RTTI where it has any (the COL at
// vtable-4): BroadcastRecord (.rdata:06d68384), CharacterRecord (06d68374),
// BehaviorRecord (06d68394), AmbientScriptRecord (06d683c0),
// MissionComputerRecord (06d6843c), NewsBroadcastRecord (06d6844c), and the
// MetaList<T> instantiations the record lists use (06d68348 CharacterRecord,
// 06d68340 BehaviorRecord, 06d68338 AmbientScriptRecord, 06d683d8
// MissionComputerRecord, 06d683d0 NewsBroadcastRecord, 06d68324 unsigned int).
// The base, room and record-list classes have no vtable and therefore no
// recoverable name; BaseEntry / RoomEntry / RecordList / SessionList /
// HandlePool are the port's names for them. Implementation:
// src/Game/Server/GF/BaseDB.cpp.
// ============================================================================

// ----------------------------------------------------------------------------
// SessionList -- the ids of the sessions subscribed to a base or a room
// (base+0x40, room+0x54), each a heap-allocated unsigned int it owns.
//
// Retail's object has the dynamic type MetaList<unsigned int>, not a class of
// its own: the constructor FUN_06d115c0 stores exactly one vptr, MetaList<
// unsigned int>'s (.text:06d115c4 -> .rdata:06d68324, whose only slot is the
// scalar deleting destructor FUN_06d117d0), and Server.dll has no OwnerList<
// unsigned int> vftable or TypeDescriptor at all. The payload ownership lives
// OUTSIDE MetaList's virtual destructor: FUN_06d115e0, called directly as the
// member destructor (.text:06d11d22 room, .text:06d12a22 base, and the unwind
// funclets 06d61a87 / 06d61ac7 / 06d61b5c / 06d61b8c), deletes every payload
// and releases the nodes, and only THEN runs MetaList<unsigned int>'s
// destructor inline (vptr restamp .text:06d1163c, Tail = Head = 0, FreeHeap).
// A class DERIVED from MetaList would carry its own vftable (its destructor
// overrides the virtual one), so this is a non-polymorphic class holding the
// MetaList at +0x00 -- the same shape RecordList<T> has below.
// ----------------------------------------------------------------------------
class SessionList
{
public:
    // FUN_06d115c0: MetaList<unsigned int>(false) on the member -- Head, Tail,
    // FreeList = 0, m_UseHeap = 0 -- and the only vptr store is MetaList's.
    SessionList()
        : m_List(false)
    {
    }

    // FUN_06d115e0: free() inlined (.text:06d115f0 .. 06d11635), then the
    // member's ~MetaList<unsigned int> (.text:06d11637 .. 06d11661).
    ~SessionList() { Free(); }

    // The room / base destructors call it before the member destructor runs
    // (.text:06d11d0f room, .text:06d12a0f base). Retail's target is the
    // ICF-folded OwnerList<CargoDesc>::free body (.text:06ce57a0): the element
    // type has a trivial destructor, so the code is the same for any T.
    // Phase 1: delete every payload and null its slot. Phase 2: every node to
    // FreeList (m_UseHeap) or deleted, then Tail = Head = 0 (MetaList::free).
    void Free();

    // FUN_06d11670: the first node whose payload equals SessionId; payloads are
    // dereferenced with no null test (.text:06d1168f).
    bool Contains(unsigned int sessionID) const;

    // FUN_06d116b0: duplicate scan, operator new(4) payload, FUN_06d11850 node
    // (MetaList::AllocNode), tail link.
    void Add(unsigned int sessionID);

    // FUN_06d11720: find, delete the payload, unlink, pool-or-delete the node.
    void Remove(unsigned int sessionID);

    // FUN_06d117c0: `MOV EAX,[ECX+4] / TEST / SETZ` -- Head == 0.
    bool empty() const { return m_List.GetHead() == nullptr; }

    // MetaList<unsigned int>::traverse on the list itself: the record lists walk
    // the sessions through their SessionList pointer, which is the MetaList's
    // own address (it sits at +0x00).
    bool Traverse(MetaNode<unsigned int>*& node, bool forward) const
    {
        return m_List.Traverse(node, forward);
    }

private:
    CMetaList<unsigned int> m_List; // +0x00 .. +0x13

    SessionList(SessionList const&) = delete;
    SessionList& operator=(SessionList const&) = delete;
};

// ----------------------------------------------------------------------------
// BroadcastRecord -- the abstract base of every game-framework record.
// Layout: vptr +0x00, Filter +0x04 (0 = every session, else the one session
// the record is visible to), bDirty +0x08 (set by the creators and by
// BaseDB::SetCharacterBehavior, cleared once a broadcast went out), the
// Common.dll properties object at +0x0c. Its own vtable (.rdata:06d68384) has
// three _purecall slots:
//   +0x00 SendUpdate(sid)          marshal the properties, IClient "update"
//   +0x04 SendDestroy(sid)         IClient "destroy" (sid, owner id, key)
//   +0x08 matches(unsigned const&)  LAB_06d11930 in every derived vtable,
//                                   `return this[0xc] == *key` (ICF-shared)
// The destructors are NOT virtual: the record lists delete through the
// concrete type (FUN_06d16dc0 / 16e60 / 16f80 / 17020 are called directly).
// ----------------------------------------------------------------------------
class CBroadcastRecord  // retail: BroadcastRecord
{
public:
    CBroadcastRecord()
        : m_Filter(0)
        , m_Dirty(false)
    {
    }

    virtual void SendUpdate(unsigned int sessionID) = 0;
    virtual void SendDestroy(unsigned int sessionID) = 0;
    virtual bool Matches(unsigned int const& key) const = 0;

    // FUN_06d11b50 (called or inlined at every dispatch site):
    // `return sid == 0 || filter == 0 || filter == sid;`
    static bool SessionPasses(unsigned int sessionID, unsigned int recordFilter)
    {
        return sessionID == 0 || recordFilter == 0 || recordFilter == sessionID;
    }

    unsigned int GetFilter() const { return m_Filter; }
    void SetFilter(unsigned int value) { m_Filter = value; }
    bool IsDirty() const { return m_Dirty; }
    void SetDirty(bool value) { m_Dirty = value; }

protected:
    ~CBroadcastRecord() {}

private:
    unsigned int m_Filter; // +0x04
    bool m_Dirty;         // +0x08
};

// operator new(0x70), vtable .rdata:06d68374. Slots: FUN_06d118c0 (IClient
// +0x78), LAB_06d11910 (IClient +0x74 with Props.RoomId, Props.Key).
class CCharacterRecord : public CBroadcastRecord  // retail: CharacterRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return m_Props.GetKey() == key; }

    CharacterProperties const& GetProps() const { return m_Props; }
    CharacterProperties& GetMutableProps() { return m_Props; }
    void SetProps(CharacterProperties const& value) { m_Props = value; }

private:
    CharacterProperties m_Props; // +0x0c
};

// operator new(0x26c), vtable .rdata:06d68394. Slots: FUN_06d11950 (IClient
// +0x80), LAB_06d119a0 (IClient +0x84 with Props.Field04 = room id, key).
class CBehaviorRecord : public CBroadcastRecord  // retail: BehaviorRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)m_Props.GetBehaviorID() == key; }

    ScriptBehavior const& GetProps() const { return m_Props; }
    ScriptBehavior& GetMutableProps() { return m_Props; }
    void SetProps(ScriptBehavior const& value) { m_Props = value; }

private:
    ScriptBehavior m_Props; // +0x0c
};

// operator new(0x20), vtable .rdata:06d683c0. Slots: FUN_06d119d0 (IClient
// +0x8c), LAB_06d11a20 (IClient +0x90 with Props.RoomId, key).
class CAmbientScriptRecord : public CBroadcastRecord  // retail: AmbientScriptRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)m_Props.GetKey() == key; }

    AmbientScriptProperties const& GetProps() const { return m_Props; }
    AmbientScriptProperties& GetMutableProps() { return m_Props; }
    void SetProps(AmbientScriptProperties const& value) { m_Props = value; }

private:
    AmbientScriptProperties m_Props; // +0x0c
};

// operator new(0x6c), vtable .rdata:06d6843c. Slots: FUN_06d11a50 (IClient
// +0x9c), LAB_06d11aa0 (IClient +0x98 with Props.BaseId, key).
class CMissionComputerRecord : public CBroadcastRecord  // retail: MissionComputerRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)m_Props.GetKey() == key; }

    MissionVendorProperties const& GetProps() const { return m_Props; }
    MissionVendorProperties& GetMutableProps() { return m_Props; }
    void SetProps(MissionVendorProperties const& value) { m_Props = value; }

private:
    MissionVendorProperties m_Props; // +0x0c
};

// operator new(0x6c), vtable .rdata:06d6844c. Slots: FUN_06d11ad0 (IClient
// +0xb0), LAB_06d11b20 (IClient +0xac with Props.BaseId, key).
class CNewsBroadcastRecord : public CBroadcastRecord  // retail: NewsBroadcastRecord
{
public:
    void SendUpdate(unsigned int sessionID) override;
    void SendDestroy(unsigned int sessionID) override;
    bool Matches(unsigned int const& key) const override { return (unsigned int)m_Props.GetKey() == key; }

    NewsBroadcastProperties const& GetProps() const { return m_Props; }
    NewsBroadcastProperties& GetMutableProps() { return m_Props; }
    void SetProps(NewsBroadcastProperties const& value) { m_Props = value; }

private:
    NewsBroadcastProperties m_Props; // +0x0c
};

// ----------------------------------------------------------------------------
// RecordList<T> -- 0x18 bytes: the owning base's / room's session list
// pointer at +0x00 (set by the owner's init() to its own SessionList) and a
// MetaList<T> of heap records at +0x04. No vtable of its own.
// ----------------------------------------------------------------------------
template <typename T>
class RecordList
{
public:
    RecordList()
        : m_Sessions(nullptr)
    {
    }

    // The member destructor inlined in FUN_06d11c20 / FUN_06d12900 and the
    // out-of-line FUN_06d161e0 / 16410 / 16640 / 16940 / 16b70: clear(), then
    // ~MetaList<T> (FUN_06d17170 + FUN_06d171b0).
    ~RecordList() { Clear(); }

    // FUN_06d16730 (ambient; inlined for the others in FUN_06d11c20 /
    // FUN_06d12900): delete every record and null its slot, MetaList::free,
    // Sessions = 0.
    void Clear()
    {
        MetaNode<T>* node = nullptr;
        while (m_Records.Traverse(node, true))
        {
            delete node->data;
            node->data = nullptr;
        }
        m_Records.Free();
        m_Sessions = nullptr;
    }

    // FUN_06d162d0 / 16500 / 16800 / 16a30 / 16c60: the first record whose
    // matches(Key) answers true, else return; SendDestroy to every session
    // the record's filter admits; delete the record; unlink and pool-or-delete
    // the node.
    void Remove(unsigned int const& key)
    {
        MetaNode<T>* node = nullptr;
        for (;;)
        {
            if (!m_Records.Traverse(node, true))
                return;
            if (node->data->Matches(key))
                break;
        }
        T* record = node->data;
        MetaNode<unsigned int>* session = nullptr;
        while (m_Sessions->Traverse(session, true))
        {
            unsigned int const sessionID = *session->data;
            if (CBroadcastRecord::SessionPasses(sessionID, record->GetFilter()))
                record->SendDestroy(sessionID);
        }
        delete record;
        m_Records.Remove(node);
    }

    // FUN_06d17120: SendUpdate to every session the record's filter admits.
    void Broadcast(T* record) const
    {
        MetaNode<unsigned int>* session = nullptr;
        while (m_Sessions->Traverse(session, true))
        {
            unsigned int const sessionID = *session->data;
            if (CBroadcastRecord::SessionPasses(sessionID, record->GetFilter()))
                record->SendUpdate(sessionID);
        }
    }

    // The common tail of the record creators (FUN_06d120b0, FUN_06d122f0 and its three twins,
    // the player character of RoomEntry::Enter), with Broadcast inlined there: the record takes
    // the filter and is appended, dirty while it is sent to every session the filter admits.
    void Add(T* record, unsigned int recordFilter)
    {
        record->SetFilter(recordFilter);
        record->SetDirty(true);
        m_Records.Append(record);
        Broadcast(record);
        record->SetDirty(false);
    }

    // Unlinks the node from the record list and pools or deletes it (the record is not deleted).
    void RemoveNode(MetaNode<T>*& node) { m_Records.Remove(node); }

    SessionList* GetSessions() const { return m_Sessions; }
    void SetSessions(SessionList* value) { m_Sessions = value; }
    CMetaList<T> const& GetRecords() const { return m_Records; }

private:
    SessionList* m_Sessions; // +0x00
    CMetaList<T> m_Records;    // +0x04


    RecordList(RecordList const&) = delete;
    RecordList& operator=(RecordList const&) = delete;
};

// The ambient-script list has one member of its own.
class AmbientScriptList : public RecordList<CAmbientScriptRecord>
{
public:
    // FUN_06d167a0(sid, room id): SendUpdate of every record the session
    // passes, then IClient +0x94 (sid, room id).
    void SendAll(unsigned int sessionID, unsigned int roomID);
};

// ----------------------------------------------------------------------------
// HandlePool -- std::bitset<4096> (0x200 bytes) + the last-allocated cursor
// at +0x200. Five in retail, each zeroed by its own __xc initializer:
//   NPC characters     DAT_06d8e328 / e528  (LAB_06d118a0)
//   script behaviours  DAT_06d8e120 / e320  (LAB_06d122d0)
//   ambient scripts    DAT_06d8df18 / e118  (LAB_06d12500)
//   mission vendors    DAT_06d8dd10 / df10  (LAB_06d13050)
//   news broadcasts    DAT_06d8db08 / dd08  (LAB_06d13330)
// ----------------------------------------------------------------------------
class HandlePool
{
public:
    bool Test(unsigned int position) const
    {
        return (m_Bits[position >> 5] & (1u << (position & 0x1f))) != 0;
    }

    // FUN_06d15d80: out-of-range throws through FUN_06d15f90.
    void Set(unsigned int position, bool value);

    // FUN_06d15720 (NPC pool): the scan below; returns the bit index + 1, or
    // -1 when every bit is taken.
    int Allocate();

    // The copy the four other creators inline (e.g. .text:06d12308 ..
    // .text:06d123eb): the same scan, returning the bit index itself, or
    // 0xffffffff when every bit is taken.
    unsigned int AllocateIndex();

    unsigned int m_Bits[0x80]; // +0x000
    unsigned int m_Last;       // +0x200
};

// ----------------------------------------------------------------------------
// RoomEntry -- 0x68 bytes, one per room of a base.
// ----------------------------------------------------------------------------
class RoomEntry
{
public:
    // FUN_06d11b70: members, then the init() body.
    RoomEntry();
    // FUN_06d11c20.
    ~RoomEntry();

    // FUN_06d11ec0.
    void Init();

    // FUN_06d11ee0: the entering player's own character record.
    void Enter(unsigned int sessionID);

    // FUN_06d120b0: an NPC character; returns its handle.
    int CreateCharacter(CharacterProperties const& props, unsigned int recordFilter);
    // FUN_06d122f0.
    unsigned int CreateBehavior(ScriptBehavior const& props, unsigned int recordFilter);
    // FUN_06d12520.
    unsigned int CreateAmbientScript(AmbientScriptProperties const& props, unsigned int recordFilter);

    // FUN_06d127d0.
    unsigned int GetCharacterOnPlacement(unsigned int sessionFilter, int placementIndex) const;

    // Stores the base id, the room id and the room's data (BaseEntry::Load).
    void SetLocation(unsigned int baseID, unsigned int roomID, RoomData* data)
    {
        m_BaseID = baseID;
        m_RoomID = roomID;
        m_Data = data;
    }
    // Unlinks the node from the character list (the record is not deleted).
    void RemoveCharacterNode(MetaNode<CCharacterRecord>*& node) { m_Characters.RemoveNode(node); }
    // RecordList::Remove on the character, behaviour and ambient-script lists.
    void RemoveCharacter(unsigned int const& key) { m_Characters.Remove(key); }
    void RemoveBehavior(unsigned int const& key) { m_Behaviors.Remove(key); }
    void RemoveAmbientScript(unsigned int const& key) { m_AmbientScripts.Remove(key); }
    // The ambient-script list sent to the session for this room.
    void SendAmbientScripts(unsigned int sessionID) { m_AmbientScripts.SendAll(sessionID, m_RoomID); }
    void AddSession(unsigned int sessionID) { m_Sessions.Add(sessionID); }
    void RemoveSession(unsigned int sessionID) { m_Sessions.Remove(sessionID); }

    unsigned int GetBaseID() const { return m_BaseID; }
    unsigned int GetRoomID() const { return m_RoomID; }
    RoomData* GetData() const { return m_Data; }
    RecordList<CCharacterRecord> const& GetCharacters() const { return m_Characters; }
    RecordList<CBehaviorRecord> const& GetBehaviors() const { return m_Behaviors; }
    AmbientScriptList const& GetAmbientScripts() const { return m_AmbientScripts; }
    SessionList const& GetSessions() const { return m_Sessions; }

private:
    unsigned int m_BaseID;                      // +0x00  RoomData+0x00
    unsigned int m_RoomID;                       // +0x04  RoomData+0x04
    RoomData* m_Data;                            // +0x08
    RecordList<CCharacterRecord> m_Characters;   // +0x0c (list +0x10)
    RecordList<CBehaviorRecord> m_Behaviors;     // +0x24 (list +0x28)
    AmbientScriptList m_AmbientScripts;         // +0x3c (list +0x40)
    SessionList m_Sessions;                     // +0x54

    RoomEntry(RoomEntry const&) = delete;
    RoomEntry& operator=(RoomEntry const&) = delete;
};

// ----------------------------------------------------------------------------
// BaseEntry -- 0x54 bytes, one per base.
// ----------------------------------------------------------------------------
class BaseEntry
{
public:
    // FUN_06d12860: members, then the init() body.
    BaseEntry();
    // FUN_06d12900.
    ~BaseEntry();

    // FUN_06d12b10.
    void Init();
    // FUN_06d12b30.
    void Load(BaseData* source);

    // FUN_06d12be0: IClient +0x70 (sid, base id, start room).
    void SendStartRoom(unsigned int sessionID);

    // FUN_06d13070.
    unsigned int CreateMissionVendor(MissionVendorProperties const& props, unsigned int recordFilter);
    // FUN_06d13270.
    void MissionVendorAcceptance(unsigned long handle, bool accepted, FmtStr const& reason,
                                   unsigned int sessionID);
    // FUN_06d13350.
    unsigned int CreateNewsBroadcast(NewsBroadcastProperties const& props, unsigned int recordFilter);

    void AddSession(unsigned int sessionID) { m_Sessions.Add(sessionID); }
    void RemoveSession(unsigned int sessionID) { m_Sessions.Remove(sessionID); }
    // RecordList::Remove on the mission-vendor and news lists.
    void RemoveMissionVendor(unsigned int const& key) { m_MissionVendors.Remove(key); }
    void RemoveNewsBroadcast(unsigned int const& key) { m_NewsBroadcasts.Remove(key); }

    unsigned int GetBaseID() const { return m_BaseID; }
    BaseData*GetData() const { return m_Data; }
    RoomEntry* GetRooms() const { return m_Rooms; }
    int GetNumRooms() const { return m_NumRooms; }
    RecordList<CMissionComputerRecord> const& GetMissionVendors() const { return m_MissionVendors; }
    RecordList<CNewsBroadcastRecord> const& GetNewsBroadcasts() const { return m_NewsBroadcasts; }
    SessionList const& GetSessions() const { return m_Sessions; }

private:
    unsigned int m_BaseID;                              // +0x00
    BaseData* m_Data;                                    // +0x04
    RoomEntry* m_Rooms;                                 // +0x08  new[] with a count prefix
    int m_NumRooms;                                      // +0x0c
    RecordList<CMissionComputerRecord> m_MissionVendors; // +0x10 (list +0x14)
    RecordList<CNewsBroadcastRecord> m_NewsBroadcasts;   // +0x28 (list +0x2c)
    SessionList m_Sessions;                             // +0x40

    BaseEntry(BaseEntry const&) = delete;
    BaseEntry& operator=(BaseEntry const&) = delete;
};

// ----------------------------------------------------------------------------
// BaseDB -- DAT_06d8da70.
// ----------------------------------------------------------------------------
class BaseDB
{
public:
    // FUN_06d13550.
    BaseDB();
    // FUN_06d13960.
    ~BaseDB();

    // FUN_06d13cc0 (IServerImpl::Startup through the thunk FUN_06d18840).
    void Init();
    // FUN_06d13bf0 (IServerImpl::Shutdown through FUN_06d18850).
    void Shutdown();
    // FUN_06d13ef0 (IServerImpl::ElapseTime through FUN_06d18860).
    void Update(float deltaTime);

    // FUN_06d140f0 / FUN_06d14170: find; a miss FDUMPs and returns 0.
    BaseEntry* FindBase(unsigned int id);
    RoomEntry* FindLocation(unsigned int id);

    // FUN_06d14230 / FUN_06d142c0: RoomData::load / unload of every room.
    void LoadBase(unsigned int sessionID, unsigned int id);
    void UnloadBase(unsigned int sessionID, unsigned int id);
    // FUN_06d14350 / FUN_06d143e0.
    void EnterLocation(unsigned int sessionID, unsigned int id);
    void ExitLocation(unsigned int sessionID, unsigned int id);
    // FUN_06d14570 / FUN_06d146e0.
    void BaseInfo(unsigned int sessionID, unsigned int id, bool full);
    void LocationInfo(unsigned int sessionID, unsigned int id, bool full);

    // FUN_06d14870 / FUN_06d149c0 / FUN_06d14ac0.
    int CreateCharacter(CharacterProperties const& props, unsigned int recordFilter);
    void DestroyCharacter(unsigned int handle);
    void SetCharacterBehavior(unsigned int handle, unsigned long behavior);
    // FUN_06d14b70 / FUN_06d14cc0.
    unsigned int CreateBehavior(ScriptBehavior const& props, unsigned int recordFilter);
    void DestroyBehavior(unsigned long handle);
    // FUN_06d14dc0 / FUN_06d14f10 / FUN_06d15010 / FUN_06d150a0.
    unsigned int CreateMissionVendor(MissionVendorProperties const& props, unsigned int recordFilter);
    void DestroyMissionVendor(unsigned long handle);
    int CountMissionVendors(unsigned int id, unsigned int sessionFilter);
    void MissionVendorAcceptance(unsigned long handle, bool accepted, FmtStr const& reason,
                                   unsigned int sessionID);
    // FUN_06d15140 / FUN_06d15290.
    unsigned int CreateNewsBroadcast(NewsBroadcastProperties const& props, unsigned int recordFilter);
    void DestroyNewsBroadcast(unsigned long handle);
    // FUN_06d15390 / FUN_06d15510.
    unsigned int CreateAmbientScript(AmbientScriptProperties const& props, unsigned int recordFilter);
    void DestroyAmbientScript(unsigned long handle);

    BaseEntry* m_Bases;                                    // +0x00  new[] with a count prefix
    int m_NumBases;                                         // +0x04
    std::map<unsigned int, BaseEntry*> m_BaseMap;          // +0x08  base id -> base
    std::map<unsigned int, RoomEntry*> m_LocationMap;      // +0x1c  room id -> room
    std::map<unsigned int, RoomEntry*> m_CharacterMap;     // +0x30  character handle -> room
    std::map<unsigned int, RoomEntry*> m_BehaviorMap;      // +0x44  behaviour handle -> room
    std::map<unsigned int, BaseEntry*> m_MissionVendorMap; // +0x58  offer handle -> base
    std::map<unsigned int, BaseEntry*> m_NewsMap;          // +0x6c  broadcast handle -> base
    std::map<unsigned int, RoomEntry*> m_AmbientScriptMap; // +0x80  ambient handle -> room

private:
    BaseDB(BaseDB const&) = delete;
    BaseDB& operator=(BaseDB const&) = delete;
};

// FUN_06d15650: `return &DAT_06d8da70;`
BaseDB* GetBaseDB();

// The three IServerImpl forwarding thunks (each `CALL FUN_06d15650 / MOV ECX,EAX`
// then the member). Retail has no symbol for them; the names are the port's.
// FUN_06d18840 -> BaseDB::init (IServerImpl::Startup, .text:06d44c4f).
void Server_SubsystemInit();
// FUN_06d18850 -> BaseDB::shutdown (IServerImpl::Shutdown, .text:06d451d5).
void Server_SubsystemShutdown();
// FUN_06d18860 -> BaseDB::update(dt) (IServerImpl::ElapseTime, .text:06d4519c;
// the float is ElapseTime's own argument, pushed from ESI).
void Server_SubsystemUpdate(float deltaTime);
