// The connection object of gundll.dll ("GUN 2.0 API Object", 0x9c bytes): the COM object with its
// eight interfaces and the internal sink of its event queue, the connection handshake with the
// list server, the host session and the server list requests. Everything runs on the thread
// that calls the methods; the reader's Read is called from DispatchQueue.
//
// Handshake: when the transport reports the m_DirectPlay connection up, the client sends
// <Connect Cx="this" m_ProtoVer="3.3"/>; the server's ConnectRes brings its RSA public key and a
// 32-bit value; the client derives an RC4 session key from four random bytes of its own and that
// value, and answers with ConInfo (the key name encrypted with the session key, the session key
// wrapped under the server's key); the server's ConInfoRes makes the status "connected" and
// queues a ConnectEv for the reader. The server is not authenticated.
//
// Retail: gundll.dll, CGunConnection (0x10001560..0x10001d1f, 0x10002880..0x10002ba4,
// 0x10004790..0x10007450, 0x10008070..0x100080c4).

#pragma once

#include "GunNetQueue.h"
#include "gun_api.h"

#include <windows.h>

#include <cstddef>

class CryptContext;
class CryptKey;
class CGunAllocator;
class GunAttributeTable;
class CGunConInfoResMsg;
class CGunConnectResMsg;
class CGunEventQueue;
class GunItemList;
class CGunMessage;
class CNetSinkBase;
struct GunBlob;
struct GunComInit;
struct GunTransportEvent;

// The m_ProtoVer of Connect (L"3.3" at 0x10049adc).
extern const wchar_t g_GunProtocolVersion[];

// 0x10008070: both flags clear.
GunComInit* GunComInitConstruct(GunComInit* comInit);
// 0x10008080: CoUninitialize when CoInitializeEx succeeded.
void GunComInitDestroy(GunComInit* comInit);
// 0x10008090: CoInitializeEx(0, COINIT_MULTITHREADED) on the calling thread, then the library's
// allocator (E_OUTOFMEMORY when it cannot be created).
HRESULT __stdcall GunComInitStart(GunComInit* comInit);

// The bases are in the original's order: the vtable pointers at +0x00..+0x20 (constructor
// 0x100015c0). The secondary interfaces reach QueryInterface, AddRef and Release through
// adjustor thunks (0x10001bd0..0x10001d10); the internal sink is not handed out.
class CGunConnection : public IGunConnection,    // +0x00 vtable 0x100493e0
                       public IGunHttp,          // +0x04 vtable 0x100493d0
                       public IGunAccount,       // +0x08 vtable 0x100493a8
                       public IGunChat,          // +0x0c vtable 0x10049358
                       public IGunFriends,       // +0x10 vtable 0x10049320 (14 entries, the
                                                 //       last NULL: GunFriendsTable)
                       public IGunHost,          // +0x14 vtable 0x100492e8
                       public IGunBrowser,       // +0x18 vtable 0x100492cc
                       public IGunXml,           // +0x1c vtable 0x100492b4
                       public CGunQueueHandler   // +0x20 vtable 0x100492b0, the internal sink
{
public:
    // 0x10001560: the class table's create function: a new object, handed out as its IUnknown
    // with one reference. E_OUTOFMEMORY when it cannot be allocated.
    static HRESULT __stdcall CreateInstance(IUnknown** object);

    // 0x100015c0: reference count 1, everything else empty.
    CGunConnection();
    // 0x100016c0: Disconnect, then the queue (the sinks of its release events deleted first), the
    // allocator, the COM init object, the sink, the strings, the crypto context, the session key,
    // the host tables and the lock. The scalar deleting destructor (0x100016a0) is slot +0x24 of
    // the primary vtable, called by Release.
    virtual ~CGunConnection();

    // 0x10001810: IUnknown and the eight interface ids; E_INVALIDARG for a null Object,
    // E_NOINTERFACE (Object not written) for any other id.
    HRESULT __stdcall QueryInterface(REFIID iid, void** object) override;
    // 0x100017c0: the count read back after the increment.
    ULONG __stdcall AddRef() override;
    // 0x100017e0: the object is deleted at zero.
    ULONG __stdcall Release() override;

    // IGunConnection (gun_api.h).
    long __stdcall Initialize(GUID* appGUIDIn, const wchar_t* gameVersionIn, unsigned long localeIn,
                              const wchar_t* keyNameIn) override;                         // 0x10002880
    long __stdcall Connect(const char* host, unsigned short port) override;                // 0x10002980
    long __stdcall Disconnect() override;                                                 // 0x10002aa0
    long __stdcall GetStatus(ConnectStatus* statusOut) override;                          // 0x10002af0
    long __stdcall GetLastError() override;                                               // 0x10002b20
    long __stdcall DispatchQueue(Gun2::IGUNQueueRead* readerIn) override;                 // 0x10002b50

    // IGunHttp (GunUnused.cpp).
    long __stdcall Request(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                           ULONG_PTR argument4) override;

    // IGunAccount (GunUnused.cpp).
    long __stdcall Login(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) override;
    long __stdcall Logout(ULONG_PTR argument1) override;
    long __stdcall CreateAccount(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3, ULONG_PTR argument4,
                                 ULONG_PTR argument5) override;
    long __stdcall ChangePassword(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) override;
    long __stdcall ChangePasswordFromHint(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                          ULONG_PTR argument4) override;
    long __stdcall GetAccountStatus(ULONG_PTR argument1, ULONG_PTR argument2) override;
    long __stdcall GetPasswordHint(ULONG_PTR argument1, ULONG_PTR argument2) override;

    // IGunChat (GunUnused.cpp).
    long __stdcall GetListOfRooms(ULONG_PTR argument1) override;
    long __stdcall JoinRoom(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) override;
    long __stdcall LeaveRoom(ULONG_PTR argument1, ULONG_PTR argument2) override;
    long __stdcall LeaveAllRooms(ULONG_PTR argument1) override;
    long __stdcall GetUsersInRoom(ULONG_PTR argument1, ULONG_PTR argument2) override;
    long __stdcall SendToRoom(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) override;
    long __stdcall SendToUser(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) override;
    long __stdcall GetSquelchList(ULONG_PTR argument1) override;
    long __stdcall SquelchAdd(ULONG_PTR argument1, ULONG_PTR argument2) override;
    long __stdcall SquelchDelete(ULONG_PTR argument1, ULONG_PTR argument2) override;
    long __stdcall CreateRoom(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3, ULONG_PTR argument4,
                              ULONG_PTR argument5, ULONG_PTR argument6) override;
    long __stdcall RoomOwner(ULONG_PTR argument1, ULONG_PTR argument2) override;
    long __stdcall AssignOwnership(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) override;
    long __stdcall SetRoomTopic(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) override;
    long __stdcall SetRoomMode(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                               ULONG_PTR argument4) override;
    long __stdcall InviteUser(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                              ULONG_PTR argument4) override;
    long __stdcall KickOutUser(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                               ULONG_PTR argument4) override;

    // IGunFriends (GunUnused.cpp).
    long __stdcall GetFriendsList(ULONG_PTR argument1) override;
    long __stdcall FriendAdd(ULONG_PTR argument1, ULONG_PTR argument2) override;
    long __stdcall FriendDelete(ULONG_PTR argument1, ULONG_PTR argument2) override;
    long __stdcall GetIgnoredList(ULONG_PTR argument1) override;
    long __stdcall IgnoredAdd(ULONG_PTR argument1, ULONG_PTR argument2) override;
    long __stdcall IgnoredDelete(ULONG_PTR argument1, ULONG_PTR argument2) override;
    long __stdcall Flags(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3, ULONG_PTR argument4) override;
    long __stdcall WhereIs(ULONG_PTR argument1, ULONG_PTR argument2) override;
    long __stdcall SetLoc(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) override;
    long __stdcall AcceptAddFriend(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) override;

    // IGunHost (GunHost.cpp, gun_api.h).
    long __stdcall CreateSession(const wchar_t* sessionName) override;                     // 0x10004790
    long __stdcall DestroySession() override;                                              // 0x10004b40
    long __stdcall AddPlayer(unsigned long playerID, const wchar_t* userName) override;    // 0x10004eb0
    long __stdcall RemovePlayer(unsigned long playerID) override;                          // 0x10005160
    long __stdcall GetPlayerCount(unsigned long* count) override;                          // 0x100052b0
    long __stdcall EnumPlayers(IGunHostEnum* gunHostEnum) override;                               // 0x100052f0
    long __stdcall SetProperty(unsigned long itemID, const char* key, const wchar_t* value) override;   // 0x100053a0
    long __stdcall GetProperty(unsigned long itemID, const char* key, wchar_t* buffer,
                               unsigned long size) override;                               // 0x10005500
    long __stdcall DeleteProperty(unsigned long itemID, const char* key) override;         // 0x10005610
    long __stdcall GetPropertyCount(unsigned long itemID, unsigned long* count) override;  // 0x10005750
    long __stdcall EnumProperties(unsigned long itemID, IGunHostEnum* gunHostEnum) override;      // 0x10005830

    // IGunBrowser (GunBrowser.cpp, gun_api.h).
    long __stdcall RequestViewList(unsigned long cx) override;                             // 0x10006bc0
    long __stdcall RequestHeaderRow(unsigned long viewID, unsigned long cx) override;      // 0x10006c50
    long __stdcall RequestPage(unsigned long viewID, unsigned long pageNo, unsigned long num, const wchar_t* str,
                               unsigned long cx) override;                                 // 0x10006ce0
    long __stdcall RequestRowPage(unsigned long viewID, unsigned long rowID, unsigned long num, const wchar_t* str,
                                  unsigned long cx) override;                              // 0x10006d90

    // IGunXml (GunUnused.cpp).
    long __stdcall CreateRow(unsigned long count, wchar_t* const* columns, Gun2::GUNServerRow** row) override;
    long __stdcall FreeRow(Gun2::GUNServerRow* row) override;
    long __stdcall CopyRow(const Gun2::GUNServerRow* row, Gun2::GUNServerRow** copy) override;

    // 0x10006e90, the internal sink: an item of the event queue by its kind: 0 a transport event
    // (OnTransportEvent with the event), 1 a message (OnMessage), 2 the m_HostData flush
    // (OnHostDataFlush); any other kind S_OK. The result goes back to the queue's Pop.
    HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage* item) override;

    // 0x100019e0: the allocator (+0x2c) and the event queue (+0x30). On a failure both are
    // freed without their destructors and the members are left as they were.
    HRESULT __stdcall CreateQueue();
    // 0x10001a70: the COM init object (+0x38), kept only when it starts.
    HRESULT __stdcall InitCom();
    // 0x100073d0: a received message: ConnectRes and ConInfoRes go to their handlers, HostDataRes
    // is dropped, every other type goes to the reader (dropped when there is none). The message
    // is deleted afterwards; the result is the handler's or the reader's.
    HRESULT __stdcall OnMessage(Gun2::GUNQueueMessage* item);
    // 0x10007450: clears the posted flag and sends the host data when it changed. S_OK.
    HRESULT __stdcall OnHostDataFlush();
    // 0x10005a90 (__thiscall): frees the host data last sent (+0x94).
    void FreeLastSentHostData();
    // 0x10005ac0: in status 2 the host data is copied (CopyHostTables), compared with the copy
    // last sent and the difference sent as m_HostData; the new copy is then kept as the last sent
    // and the changed flag cleared. In any other status the last sent copy is freed. Nothing is
    // sent while there was and is no session.
    HRESULT __stdcall SendHostData();
    // 0x10005d90: a copy of the session's items in which item 0 also carries the connection's
    // properties and NumP (the number of players). S_OK and *Copy untouched without a session.
    HRESULT __stdcall CopyHostTables(GunItemList** copy);

    // 0x10001970: the message's UTF-8 text sent through the sink, one transport message.
    HRESULT __stdcall SendGunMessage(CGunMessage* message);
    // 0x10001b10: Text as UTF-8 with its NUL, encrypted with the session key, in a new blob.
    // 0xC1120405 without a session key.
    HRESULT __stdcall EncryptString(GunBlob** blob, const wchar_t* text);
    // 0x10005a40: marks the host data changed and posts one flush item (kind 2) unless one is
    // pending. Returns S_OK.
    HRESULT __stdcall ScheduleHostDataFlush();

    // 0x10006ee0: a transport event. Connected: sends Connect. Connect failed / disconnected:
    // deletes the sink when it is the current one, posts ConnectFailedEv / DisconnectEv and sets
    // status 4 (with the event's result as the last error) / status 3. Release (port-only,
    // posted by Disconnect): deletes the closed sink. Other kinds: nothing.
    HRESULT __stdcall OnTransportEvent(const GunTransportEvent* event);
    // 0x100070b0: ConnectRes. HR < 0: status 4 with HR as the last error. Otherwise the key
    // exchange and the ConInfo reply; a failing step leaves the status as it is.
    HRESULT __stdcall OnConnectRes(CGunConnectResMsg* message);
    // 0x100072b0: ConInfoRes. HR < 0: status 4 with HR as the last error. Otherwise posts
    // ConnectEv (Time) and sets status 2 (status 4 when the post fails), then schedules a
    // m_HostData flush when a host session exists.
    HRESULT __stdcall OnConInfoRes(CGunConInfoResMsg* message);

    volatile long m_RefCount;                      // +0x24 1 after construction
    unsigned char m_Initialized;                  // +0x28 set by Initialize
    unsigned char Pad_0x29[3];
    CGunAllocator* m_Allocator;                    // +0x2c the event queue's allocator
    CGunEventQueue* m_EventQueue;                  // +0x30
    Gun2::IGUNQueueRead* m_Reader;                 // +0x34 during DispatchQueue
    GunComInit* m_ComInit;                        // +0x38 COM initialisation object
    CNetSinkBase* m_Sink;                          // +0x3c sink of the current m_DirectPlay connection;
                                                 // kept after a failed Connect
    IGunConnection::ConnectStatus m_Status;        // +0x40
    HRESULT m_LastError;                           // +0x44 the failure in status 4
    GUID m_AppGUID;                                // +0x48 Initialize argument 1
    wchar_t* m_GameVersion;                        // +0x58 Initialize argument 2, a copy
    wchar_t* m_AppGUIDText;                        // +0x5c "{...}" of m_AppGUID, sent in ConInfo
    unsigned long m_Locale;                        // +0x60 Initialize argument 3, sent in ConInfo
    wchar_t* m_KeyName;                            // +0x64 Initialize argument 4, sent encrypted
    CryptContext* m_CryptContext;                 // +0x68 created by the first ConnectRes
    CryptKey* m_SessionKey;                       // +0x6c the RC4 key of the last key exchange
    CRITICAL_SECTION m_Lock;                       // +0x70
    unsigned char m_HostDataDirty;                // +0x88
    unsigned char m_FlushPosted;                  // +0x89
    unsigned char Pad_0x8a[2];
    GunAttributeTable* m_ConnectionAttributes;    // +0x8c GameV and Locale (0x10004790)
    GunItemList* m_SessionItems;                  // +0x90 the host session; null without one
    GunItemList* m_LastSentItems;                 // +0x94 the copy of the session last sent
                                                 // (0x10005d51); freed by Disconnect
    unsigned char m_HTTPBusy;                     // +0x98 an HTTP request runs (0x10002bfa)
    unsigned char Pad_0x99[3];
};

static_assert(offsetof(CGunConnection, m_RefCount) == 0x24, "connection reference count");
static_assert(offsetof(CGunConnection, m_EventQueue) == 0x30, "connection event queue");
static_assert(offsetof(CGunConnection, m_Sink) == 0x3c, "connection sink");
static_assert(offsetof(CGunConnection, m_Status) == 0x40 && offsetof(CGunConnection, m_LastError) == 0x44, "status");
static_assert(offsetof(CGunConnection, m_AppGUIDText) == 0x5c && offsetof(CGunConnection, m_KeyName) == 0x64, "texts");
static_assert(offsetof(CGunConnection, m_CryptContext) == 0x68 && offsetof(CGunConnection, m_SessionKey) == 0x6c, "keys");
static_assert(offsetof(CGunConnection, m_Lock) == 0x70 && offsetof(CGunConnection, m_HostDataDirty) == 0x88, "lock");
static_assert(offsetof(CGunConnection, m_SessionItems) == 0x90 && offsetof(CGunConnection, m_HTTPBusy) == 0x98, "host");
static_assert(sizeof(CGunConnection) == 0x9c, "CGunConnection footprint");
