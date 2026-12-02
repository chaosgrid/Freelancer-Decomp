// The connection object of gundll.dll ("GUN 2.0 API Object", 0x9c bytes): the COM object with its
// eight interfaces and the internal sink of its event queue, the connection handshake with the
// list server, the host session and the server list requests. Everything runs on the thread
// that calls the methods; the reader's Read is called from DispatchQueue.
//
// Handshake: when the transport reports the DirectPlay connection up, the client sends
// <Connect Cx="this" ProtoVer="3.3"/>; the server's ConnectRes brings its RSA public key and a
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

class CCryptContext;
class CCryptKey;
class CGunAllocator;
class CGunAttributeTable;
class CGunConInfoResMsg;
class CGunConnectResMsg;
class CGunEventQueue;
class CGunItemList;
class CGunMessage;
class CNetSinkBase;
struct FGunBlob;
struct FGunComInit;
struct FGunTransportEvent;

// The ProtoVer of Connect (L"3.3" at 0x10049adc).
extern const wchar_t GunProtocolVersion[];

// 0x10008070: both flags clear.
FGunComInit* GunComInitConstruct(FGunComInit* ComInit);
// 0x10008080: CoUninitialize when CoInitializeEx succeeded.
void GunComInitDestroy(FGunComInit* ComInit);
// 0x10008090: CoInitializeEx(0, COINIT_MULTITHREADED) on the calling thread, then the library's
// allocator (E_OUTOFMEMORY when it cannot be created).
HRESULT __stdcall GunComInitStart(FGunComInit* ComInit);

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
    static HRESULT __stdcall CreateInstance(IUnknown** Object);

    // 0x100015c0: reference count 1, everything else empty.
    CGunConnection();
    // 0x100016c0: Disconnect, then the queue (the sinks of its release events deleted first), the
    // allocator, the COM init object, the sink, the strings, the crypto context, the session key,
    // the host tables and the lock. The scalar deleting destructor (0x100016a0) is slot +0x24 of
    // the primary vtable, called by Release.
    virtual ~CGunConnection();

    // 0x10001810: IUnknown and the eight interface ids; E_INVALIDARG for a null Object,
    // E_NOINTERFACE (Object not written) for any other id.
    HRESULT __stdcall QueryInterface(REFIID Iid, void** Object) override;
    // 0x100017c0: the count read back after the increment.
    ULONG __stdcall AddRef() override;
    // 0x100017e0: the object is deleted at zero.
    ULONG __stdcall Release() override;

    // IGunConnection (gun_api.h).
    long __stdcall Initialize(GUID* AppGuidIn, const wchar_t* GameVersionIn, unsigned long LocaleIn,
                              const wchar_t* KeyNameIn) override;                         // 0x10002880
    long __stdcall Connect(const char* Host, unsigned short Port) override;                // 0x10002980
    long __stdcall Disconnect() override;                                                 // 0x10002aa0
    long __stdcall GetStatus(ConnectStatus* StatusOut) override;                          // 0x10002af0
    long __stdcall GetLastError() override;                                               // 0x10002b20
    long __stdcall DispatchQueue(Gun2::IGUNQueueRead* ReaderIn) override;                 // 0x10002b50

    // IGunHttp (GunUnused.cpp).
    long __stdcall Request(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3,
                           ULONG_PTR Argument4) override;

    // IGunAccount (GunUnused.cpp).
    long __stdcall Login(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3) override;
    long __stdcall Logout(ULONG_PTR Argument1) override;
    long __stdcall CreateAccount(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3, ULONG_PTR Argument4,
                                 ULONG_PTR Argument5) override;
    long __stdcall ChangePassword(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3) override;
    long __stdcall ChangePasswordFromHint(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3,
                                          ULONG_PTR Argument4) override;
    long __stdcall GetAccountStatus(ULONG_PTR Argument1, ULONG_PTR Argument2) override;
    long __stdcall GetPasswordHint(ULONG_PTR Argument1, ULONG_PTR Argument2) override;

    // IGunChat (GunUnused.cpp).
    long __stdcall GetListOfRooms(ULONG_PTR Argument1) override;
    long __stdcall JoinRoom(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3) override;
    long __stdcall LeaveRoom(ULONG_PTR Argument1, ULONG_PTR Argument2) override;
    long __stdcall LeaveAllRooms(ULONG_PTR Argument1) override;
    long __stdcall GetUsersInRoom(ULONG_PTR Argument1, ULONG_PTR Argument2) override;
    long __stdcall SendToRoom(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3) override;
    long __stdcall SendToUser(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3) override;
    long __stdcall GetSquelchList(ULONG_PTR Argument1) override;
    long __stdcall SquelchAdd(ULONG_PTR Argument1, ULONG_PTR Argument2) override;
    long __stdcall SquelchDelete(ULONG_PTR Argument1, ULONG_PTR Argument2) override;
    long __stdcall CreateRoom(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3, ULONG_PTR Argument4,
                              ULONG_PTR Argument5, ULONG_PTR Argument6) override;
    long __stdcall RoomOwner(ULONG_PTR Argument1, ULONG_PTR Argument2) override;
    long __stdcall AssignOwnership(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3) override;
    long __stdcall SetRoomTopic(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3) override;
    long __stdcall SetRoomMode(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3,
                               ULONG_PTR Argument4) override;
    long __stdcall InviteUser(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3,
                              ULONG_PTR Argument4) override;
    long __stdcall KickOutUser(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3,
                               ULONG_PTR Argument4) override;

    // IGunFriends (GunUnused.cpp).
    long __stdcall GetFriendsList(ULONG_PTR Argument1) override;
    long __stdcall FriendAdd(ULONG_PTR Argument1, ULONG_PTR Argument2) override;
    long __stdcall FriendDelete(ULONG_PTR Argument1, ULONG_PTR Argument2) override;
    long __stdcall GetIgnoredList(ULONG_PTR Argument1) override;
    long __stdcall IgnoredAdd(ULONG_PTR Argument1, ULONG_PTR Argument2) override;
    long __stdcall IgnoredDelete(ULONG_PTR Argument1, ULONG_PTR Argument2) override;
    long __stdcall Flags(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3, ULONG_PTR Argument4) override;
    long __stdcall WhereIs(ULONG_PTR Argument1, ULONG_PTR Argument2) override;
    long __stdcall SetLoc(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3) override;
    long __stdcall AcceptAddFriend(ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3) override;

    // IGunHost (GunHost.cpp, gun_api.h).
    long __stdcall CreateSession(const wchar_t* SessionName) override;                     // 0x10004790
    long __stdcall DestroySession() override;                                              // 0x10004b40
    long __stdcall AddPlayer(unsigned long PlayerId, const wchar_t* UserName) override;    // 0x10004eb0
    long __stdcall RemovePlayer(unsigned long PlayerId) override;                          // 0x10005160
    long __stdcall GetPlayerCount(unsigned long* Count) override;                          // 0x100052b0
    long __stdcall EnumPlayers(IGunHostEnum* Enum) override;                               // 0x100052f0
    long __stdcall SetProperty(unsigned long ItemId, const char* Key, const wchar_t* Value) override;   // 0x100053a0
    long __stdcall GetProperty(unsigned long ItemId, const char* Key, wchar_t* Buffer,
                               unsigned long Size) override;                               // 0x10005500
    long __stdcall DeleteProperty(unsigned long ItemId, const char* Key) override;         // 0x10005610
    long __stdcall GetPropertyCount(unsigned long ItemId, unsigned long* Count) override;  // 0x10005750
    long __stdcall EnumProperties(unsigned long ItemId, IGunHostEnum* Enum) override;      // 0x10005830

    // IGunBrowser (GunBrowser.cpp, gun_api.h).
    long __stdcall RequestViewList(unsigned long Cx) override;                             // 0x10006bc0
    long __stdcall RequestHeaderRow(unsigned long ViewId, unsigned long Cx) override;      // 0x10006c50
    long __stdcall RequestPage(unsigned long ViewId, unsigned long PageNo, unsigned long Num, const wchar_t* Str,
                               unsigned long Cx) override;                                 // 0x10006ce0
    long __stdcall RequestRowPage(unsigned long ViewId, unsigned long RowId, unsigned long Num, const wchar_t* Str,
                                  unsigned long Cx) override;                              // 0x10006d90

    // IGunXml (GunUnused.cpp).
    long __stdcall CreateRow(unsigned long Count, wchar_t* const* Columns, Gun2::GUNServerRow** Row) override;
    long __stdcall FreeRow(Gun2::GUNServerRow* Row) override;
    long __stdcall CopyRow(const Gun2::GUNServerRow* Row, Gun2::GUNServerRow** Copy) override;

    // 0x10006e90, the internal sink: an item of the event queue by its kind: 0 a transport event
    // (OnTransportEvent with the event), 1 a message (OnMessage), 2 the HostData flush
    // (OnHostDataFlush); any other kind S_OK. The result goes back to the queue's Pop.
    HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage* Item) override;

    // 0x100019e0: the allocator (+0x2c) and the event queue (+0x30). On a failure both are
    // freed without their destructors and the members are left as they were.
    HRESULT __stdcall CreateQueue();
    // 0x10001a70: the COM init object (+0x38), kept only when it starts.
    HRESULT __stdcall InitCom();
    // 0x100073d0: a received message: ConnectRes and ConInfoRes go to their handlers, HostDataRes
    // is dropped, every other type goes to the reader (dropped when there is none). The message
    // is deleted afterwards; the result is the handler's or the reader's.
    HRESULT __stdcall OnMessage(Gun2::GUNQueueMessage* Item);
    // 0x10007450: clears the posted flag and sends the host data when it changed. S_OK.
    HRESULT __stdcall OnHostDataFlush();
    // 0x10005a90 (__thiscall): frees the host data last sent (+0x94).
    void FreeLastSentHostData();
    // 0x10005ac0: in status 2 the host data is copied (CopyHostTables), compared with the copy
    // last sent and the difference sent as HostData; the new copy is then kept as the last sent
    // and the changed flag cleared. In any other status the last sent copy is freed. Nothing is
    // sent while there was and is no session.
    HRESULT __stdcall SendHostData();
    // 0x10005d90: a copy of the session's items in which item 0 also carries the connection's
    // properties and NumP (the number of players). S_OK and *Copy untouched without a session.
    HRESULT __stdcall CopyHostTables(CGunItemList** Copy);

    // 0x10001970: the message's UTF-8 text sent through the sink, one transport message.
    HRESULT __stdcall SendGunMessage(CGunMessage* Message);
    // 0x10001b10: Text as UTF-8 with its NUL, encrypted with the session key, in a new blob.
    // 0xC1120405 without a session key.
    HRESULT __stdcall EncryptString(FGunBlob** Blob, const wchar_t* Text);
    // 0x10005a40: marks the host data changed and posts one flush item (kind 2) unless one is
    // pending. Returns S_OK.
    HRESULT __stdcall ScheduleHostDataFlush();

    // 0x10006ee0: a transport event. Connected: sends Connect. Connect failed / disconnected:
    // deletes the sink when it is the current one, posts ConnectFailedEv / DisconnectEv and sets
    // status 4 (with the event's result as the last error) / status 3. Release (port-only,
    // posted by Disconnect): deletes the closed sink. Other kinds: nothing.
    HRESULT __stdcall OnTransportEvent(const FGunTransportEvent* Event);
    // 0x100070b0: ConnectRes. HR < 0: status 4 with HR as the last error. Otherwise the key
    // exchange and the ConInfo reply; a failing step leaves the status as it is.
    HRESULT __stdcall OnConnectRes(CGunConnectResMsg* Message);
    // 0x100072b0: ConInfoRes. HR < 0: status 4 with HR as the last error. Otherwise posts
    // ConnectEv (Time) and sets status 2 (status 4 when the post fails), then schedules a
    // HostData flush when a host session exists.
    HRESULT __stdcall OnConInfoRes(CGunConInfoResMsg* Message);

    volatile long RefCount;                      // +0x24 1 after construction
    unsigned char bInitialized;                  // +0x28 set by Initialize
    unsigned char Pad_0x29[3];
    CGunAllocator* Allocator;                    // +0x2c the event queue's allocator
    CGunEventQueue* EventQueue;                  // +0x30
    Gun2::IGUNQueueRead* Reader;                 // +0x34 during DispatchQueue
    FGunComInit* ComInit;                        // +0x38 COM initialisation object
    CNetSinkBase* Sink;                          // +0x3c sink of the current DirectPlay connection;
                                                 // kept after a failed Connect
    IGunConnection::ConnectStatus Status;        // +0x40
    HRESULT LastError;                           // +0x44 the failure in status 4
    GUID AppGuid;                                // +0x48 Initialize argument 1
    wchar_t* GameVersion;                        // +0x58 Initialize argument 2, a copy
    wchar_t* AppGuidText;                        // +0x5c "{...}" of AppGuid, sent in ConInfo
    unsigned long Locale;                        // +0x60 Initialize argument 3, sent in ConInfo
    wchar_t* KeyName;                            // +0x64 Initialize argument 4, sent encrypted
    CCryptContext* CryptContext;                 // +0x68 created by the first ConnectRes
    CCryptKey* SessionKey;                       // +0x6c the RC4 key of the last key exchange
    CRITICAL_SECTION Lock;                       // +0x70
    unsigned char bHostDataDirty;                // +0x88
    unsigned char bFlushPosted;                  // +0x89
    unsigned char Pad_0x8a[2];
    CGunAttributeTable* ConnectionAttributes;    // +0x8c GameV and Locale (0x10004790)
    CGunItemList* SessionItems;                  // +0x90 the host session; null without one
    CGunItemList* LastSentItems;                 // +0x94 the copy of the session last sent
                                                 // (0x10005d51); freed by Disconnect
    unsigned char bHttpBusy;                     // +0x98 an HTTP request runs (0x10002bfa)
    unsigned char Pad_0x99[3];
};

static_assert(offsetof(CGunConnection, RefCount) == 0x24, "connection reference count");
static_assert(offsetof(CGunConnection, EventQueue) == 0x30, "connection event queue");
static_assert(offsetof(CGunConnection, Sink) == 0x3c, "connection sink");
static_assert(offsetof(CGunConnection, Status) == 0x40 && offsetof(CGunConnection, LastError) == 0x44, "status");
static_assert(offsetof(CGunConnection, AppGuidText) == 0x5c && offsetof(CGunConnection, KeyName) == 0x64, "texts");
static_assert(offsetof(CGunConnection, CryptContext) == 0x68 && offsetof(CGunConnection, SessionKey) == 0x6c, "keys");
static_assert(offsetof(CGunConnection, Lock) == 0x70 && offsetof(CGunConnection, bHostDataDirty) == 0x88, "lock");
static_assert(offsetof(CGunConnection, SessionItems) == 0x90 && offsetof(CGunConnection, bHttpBusy) == 0x98, "host");
static_assert(sizeof(CGunConnection) == 0x9c, "CGunConnection footprint");
