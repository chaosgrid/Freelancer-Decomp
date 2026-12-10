// The COM surface of gundll.dll as its callers see it: the class id, the eight interfaces, the
// reader interface the caller implements, and the queue item and message bodies a reader
// receives.
//
// Every interface starts with QueryInterface, AddRef and Release of the one object, which all
// interfaces share.
//
// Names: the original's own names are known only for IGunConnection, IGunHost, IGunBrowser,
// IGunConnection::ConnectStatus, Gun2::GUNQueueMessage and Gun2::IGUNQueueRead with its method
// Read. Every other method name, the other interface and structure names (IGunHttp,
// IGunAccount, IGunFriends, IGunChat, IGunXml, GUNMessage, GUNResponse, GUNServerRow,
// GUNPageRes, IGunHostEnum) and the GUN_E_ names describe what the code does; they are not the
// original's.
//
// Retail: gundll.dll, COM class and interfaces.

#pragma once

#include <windows.h>
#include <unknwn.h>

#include <cstddef>

// Class "GUN 2.0 API Object", threading model "Both".
inline constexpr GUID CLSID_GunConnection = {0x76633332, 0x52a2, 0x4460, {0xb0, 0x89, 0x35, 0x41, 0xa8, 0x44, 0x3c, 0x9a}};

// Interface ids {EEEEEExx-85EA-40F7-8157-CD07A138B49F}; QueryInterface maps each one to the
// matching interface of the one object.
inline constexpr GUID IID_IGunConnection = {0xeeeeee21, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// One HTTP request method; never queried by the game.
inline constexpr GUID IID_IGunHttp = {0xeeeeee22, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// Account messages GUN_TYPE_LOGIN..GUN_TYPE_GET_PASSWORD_HINT; never queried by the game.
inline constexpr GUID IID_IGunAccount = {0xeeeeee23, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// Friends messages GUN_TYPE_GET_FRIENDS_LIST..GUN_TYPE_ACCEPT_ADD_FRIEND; never queried by the
// game.
inline constexpr GUID IID_IGunFriends = {0xeeeeee24, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// Chat room messages GUN_TYPE_GET_LIST_OF_ROOMS..GUN_TYPE_KICK_OUT_USER; never queried by the
// game.
inline constexpr GUID IID_IGunChat = {0xeeeeee25, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
inline constexpr GUID IID_IGunHost = {0xeeeeee26, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
inline constexpr GUID IID_IGunBrowser = {0xeeeeee27, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// Three wrappers over the message layer; never queried by the game.
inline constexpr GUID IID_IGunXml = {0xeeeeee28, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};

namespace Gun2
{
    // A message object as a reader sees it. The library owns it and deletes it, through its
    // deleting destructor, after the reader returns.
    struct GUNMessage
    {
        const void* const* VTable;     // +0x00 {Serialize, deleting destructor, Parse}
        // +0x04 1 once filled by an Init function or by Parse; 1 for every message a reader
        // receives
        unsigned char Ready;
        unsigned long Type;            // +0x08 type code (Protocol.h), e.g. GUN_TYPE_PAGE_RES
        // +0x0c parsed document of a received message; a message that has one is also sent
        // from it
        void* Document;
        char* Text;                    // +0x10 UTF-8 text cached on the first send
        unsigned long TextCapacity;    // +0x14 bytes allocated for Text
        unsigned long TextLength;      // +0x18 bytes of Text, the terminating NUL included
    };

    // A response: the request's correlation value and the result (both parsed as
    // hexadecimal).
    struct GUNResponse : GUNMessage
    {
        unsigned long Cx;              // +0x1c correlation value of the request
        HRESULT Hr;                    // +0x20 result
    };

    // One row of a page as Freelancer reads it. The library builds a row from the attributes
    // of a <Row> element in document order (the column count, then one text per column);
    // Freelancer reads columns 1..5 without checking the count, in the order the list server
    // sends them.
    struct GUNServerRow
    {
        unsigned long ColumnCount;     // +0x00 not read by freelancer.exe
        const wchar_t* RowID;          // +0x04 column 0; not read by freelancer.exe
        const wchar_t* Name;           // +0x08 column 1, the host's GName
        const wchar_t* Description;    // +0x0c column 2, GameDesc
        const wchar_t* Version;        // +0x10 column 3, GameV, read with _wtoi
        const wchar_t* GameOpts;       // +0x14 column 4, "ports:max:pw:pvp:new:sig:id"
        const wchar_t* Address;        // +0x18 column 5, dotted IPv4 text
    };

    // PageRes (GUN_TYPE_PAGE_RES), the answer to IGunBrowser::RequestPage.
    struct GUNPageRes : GUNResponse
    {
        unsigned long RowCount;        // +0x24 number of <Row> children (Cnt is not read)
        GUNServerRow** Rows;           // +0x28 RowCount rows; null when RowCount is 0
        unsigned long ViewID;          // +0x2c Vid, 0 when absent
        unsigned long ViewIndex;       // +0x30 VIdx, 0 when absent
        unsigned long ViewTotal;       // +0x34 VTotal, 0 when absent
    };

    // The queue item passed to IGUNQueueRead::Read: the reader's copy of the item the
    // library posted to its event queue (a message is posted as {4, 1, 0, 0, message}).
    struct GUNQueueMessage
    {
        // 4 in every item the library posts; bit 0 queues the item at the front; not read by
        // readers
        unsigned long Flags;
        // 1 for a message (0 transport event, 2 host data flush; those two never reach a
        // reader)
        unsigned long Kind;
        // the DirectPlay message id of a transport item; 0 in every item a reader gets
        unsigned long MessageID;
        unsigned long Size;            // added to the queue's byte count; 0
        GUNMessage* Body;              // the message, owned by the library
    };

    static_assert(sizeof(GUNMessage) == 0x1c, "message base footprint");
    static_assert(offsetof(GUNMessage, Type) == 0x08, "message type code");
    static_assert(offsetof(GUNResponse, Cx) == 0x1c && offsetof(GUNResponse, Hr) == 0x20, "Cx, HR");
    static_assert(offsetof(GUNPageRes, RowCount) == 0x24 && offsetof(GUNPageRes, Rows) == 0x28, "rows");
    static_assert(offsetof(GUNPageRes, ViewTotal) == 0x34 && sizeof(GUNPageRes) == 0x38, "PageRes");
    static_assert(offsetof(GUNServerRow, Name) == 0x08 && offsetof(GUNServerRow, Address) == 0x18, "row");
}

namespace Gun2
{
    // Implemented by the caller (DALib CGunWrapper, freelancer.exe CLoginMgr). Read runs on the
    // thread that calls IGunConnection::DispatchQueue. The interface and method names are the
    // original's.
    struct IGUNQueueRead
    {
        // A negative result counts as a failed item: DispatchQueue then returns S_FALSE.
        virtual long __stdcall Read(GUNQueueMessage* message) = 0;
    };
}

// Implemented by the caller of IGunHost::EnumPlayers / EnumProperties.
struct IGunHostEnum
{
    // Called for every player item: (player id, its "User" text). A negative result stops the
    // enumeration.
    virtual HRESULT __stdcall Player(unsigned long playerID, const wchar_t* userName) = 0;
    // Called for every property of an item: (name, value).
    virtual HRESULT __stdcall Property(const char* key, const wchar_t* value) = 0;
};

// {EEEEEE21}, the object's primary interface.
struct IGunConnection : public IUnknown
{
    // Status written by GetStatus: STATUS_NONE before the first Connect.
    enum ConnectStatus
    {
        STATUS_NONE = 0,
        STATUS_CONNECTING = 1,   // Connect returned E_PENDING; DirectPlay connect or handshake runs
        STATUS_CONNECTED = 2,    // ConInfoRes received
        STATUS_DISCONNECTED = 3, // Disconnect, or the session ended
        STATUS_FAILED = 4,       // connect or handshake failed; GetLastError has the result
    };

    // appGUID is the DirectPlay application, gameVersion the "GameV" text a host reports,
    // locale its "Locale" number, keyName the text sent encrypted in ConInfo.
    // GUN_E_ALREADYINITIALIZED on a second call.
    virtual long __stdcall Initialize(GUID* appGUID, const wchar_t* gameVersion, unsigned long locale,
                                      const wchar_t* keyName) = 0;
    // GUN_E_NOTINITIALIZED before Initialize; E_PENDING when the DirectPlay connect started
    // (STATUS_CONNECTING).
    virtual long __stdcall Connect(const char* host, unsigned short port) = 0;
    // GUN_E_CLOSED when not connected; STATUS_DISCONNECTED.
    virtual long __stdcall Disconnect() = 0;
    virtual long __stdcall GetStatus(ConnectStatus* status) = 0;
    // The failure result in STATUS_FAILED, else 0.
    virtual long __stdcall GetLastError() = 0;
    // Runs the transport and the event queue on the calling thread; every message for the
    // caller goes to reader->Read. 0 when the queue is empty; S_FALSE when the handling of an
    // item failed (a negative result of reader->Read included): the items behind it wait for the
    // next call. GUN_E_NOTINITIALIZED before Initialize.
    virtual long __stdcall DispatchQueue(Gun2::IGUNQueueRead* reader) = 0;
    // The object's deleting destructor, called by Release, is not part of the interface.
};

// {EEEEEE26}. Item 0 is the session, items 1..n are players; every change schedules one
// HostData message, sent by the next DispatchQueue.
struct IGunHost : public IUnknown
{
    // In this order: GUN_E_NOTINITIALIZED before IGunConnection::Initialize, E_INVALIDARG for a
    // null or empty name, GUN_E_ALREADYINITIALIZED while a session exists.
    virtual long __stdcall CreateSession(const wchar_t* sessionName) = 0;
    // GUN_E_INVALIDOPERATION without a session.
    virtual long __stdcall DestroySession() = 0;
    // GUN_E_PLAYEREXISTS when the id exists; E_INVALIDARG for id 0 or an empty name.
    virtual long __stdcall AddPlayer(unsigned long playerID, const wchar_t* userName) = 0;
    // GUN_E_NOPLAYER when the id does not exist.
    virtual long __stdcall RemovePlayer(unsigned long playerID) = 0;
    // The number of items minus one.
    virtual long __stdcall GetPlayerCount(unsigned long* count) = 0;
    // gunHostEnum->Player for every player item.
    virtual long __stdcall EnumPlayers(IGunHostEnum* gunHostEnum) = 0;
    // itemID 0 is the session. GUN_E_NOTINITIALIZED before IGunConnection::Initialize and also
    // while no session exists; then E_INVALIDARG for a null or empty key or a null value;
    // GUN_E_READONLYATTRIBUTE for a read-only key of item 0; GUN_E_NOPLAYER for an unknown item.
    virtual long __stdcall SetProperty(unsigned long itemID, const char* key, const wchar_t* value) = 0;
    // size in characters.
    virtual long __stdcall GetProperty(unsigned long itemID, const char* key, wchar_t* buffer,
                                       unsigned long size) = 0;
    // "GName" and "User" cannot be deleted.
    virtual long __stdcall DeleteProperty(unsigned long itemID, const char* key) = 0;
    // Item 0 counts the connection's properties too.
    virtual long __stdcall GetPropertyCount(unsigned long itemID, unsigned long* count) = 0;
    // gunHostEnum->Property for every property of the item.
    virtual long __stdcall EnumProperties(unsigned long itemID, IGunHostEnum* gunHostEnum) = 0;
};

// {EEEEEE27}. Each method sends one request; GUN_E_NOTCONNECTED when not connected. The answer
// arrives at the reader with the same cx.
struct IGunBrowser : public IUnknown
{
    // ViewList -> ViewListRes.
    virtual long __stdcall RequestViewList(unsigned long cx) = 0;
    // HdrRow -> HdrRowRes.
    virtual long __stdcall RequestHeaderRow(unsigned long viewID, unsigned long cx) = 0;
    // Page -> PageRes. A null str is sent as "".
    virtual long __stdcall RequestPage(unsigned long viewID, unsigned long pageNo, unsigned long num,
                                       const wchar_t* str, unsigned long cx) = 0;
    // RowPg -> RowPgRes.
    virtual long __stdcall RequestRowPage(unsigned long viewID, unsigned long rowID, unsigned long num,
                                          const wchar_t* str, unsigned long cx) = 0;
};

// The four interfaces the game never queries, and the row helpers. Their method counts and
// argument counts are the original's; the meaning of most arguments is not known, so they are
// given as ArgumentN (a number or a pointer).

// {EEEEEE22}.
struct IGunHttp : public IUnknown
{
    // One HTTP GET on a thread of its own (WinINet); E_POINTER for a null first argument, E_FAIL
    // while a request runs.
    virtual long __stdcall Request(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                   ULONG_PTR argument4) = 0;
};

// {EEEEEE23}. Each method sends one account message; GUN_E_NOTCONNECTED when not connected.
struct IGunAccount : public IUnknown
{
    // Sends GUN_TYPE_LOGIN.
    virtual long __stdcall Login(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // Sends GUN_TYPE_LOGOUT.
    virtual long __stdcall Logout(ULONG_PTR argument1) = 0;
    // Sends GUN_TYPE_CREATE_ACCOUNT.
    virtual long __stdcall CreateAccount(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                         ULONG_PTR argument4, ULONG_PTR argument5) = 0;
    // Sends GUN_TYPE_CHANGE_PASSWORD.
    virtual long __stdcall ChangePassword(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // Sends GUN_TYPE_CHANGE_PASSWORD_FROM_HINT.
    virtual long __stdcall ChangePasswordFromHint(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                                  ULONG_PTR argument4) = 0;
    // Sends GUN_TYPE_GET_ACCOUNT_STATUS.
    virtual long __stdcall GetAccountStatus(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // Sends GUN_TYPE_GET_PASSWORD_HINT.
    virtual long __stdcall GetPasswordHint(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
};

// {EEEEEE25}. Each method sends one chat message GUN_TYPE_GET_LIST_OF_ROOMS..
// GUN_TYPE_KICK_OUT_USER; GUN_E_NOTCONNECTED when not connected.
struct IGunChat : public IUnknown
{
    virtual long __stdcall GetListOfRooms(ULONG_PTR argument1) = 0;
    virtual long __stdcall JoinRoom(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    virtual long __stdcall LeaveRoom(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    virtual long __stdcall LeaveAllRooms(ULONG_PTR argument1) = 0;
    virtual long __stdcall GetUsersInRoom(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    virtual long __stdcall SendToRoom(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    virtual long __stdcall SendToUser(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    virtual long __stdcall GetSquelchList(ULONG_PTR argument1) = 0;
    virtual long __stdcall SquelchAdd(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    virtual long __stdcall SquelchDelete(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    virtual long __stdcall CreateRoom(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                      ULONG_PTR argument4, ULONG_PTR argument5, ULONG_PTR argument6) = 0;
    virtual long __stdcall RoomOwner(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    virtual long __stdcall AssignOwnership(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // Sends GUN_TYPE_SET_ROOM_TOPIC.
    virtual long __stdcall SetRoomTopic(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // Sends GUN_TYPE_SET_ROOM_MODE.
    virtual long __stdcall SetRoomMode(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                       ULONG_PTR argument4) = 0;
    virtual long __stdcall InviteUser(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                      ULONG_PTR argument4) = 0;
    virtual long __stdcall KickOutUser(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                       ULONG_PTR argument4) = 0;
};

// {EEEEEE24}. Each method sends one friends message GUN_TYPE_GET_FRIENDS_LIST..
// GUN_TYPE_ACCEPT_ADD_FRIEND; GUN_E_NOTCONNECTED when not connected.
struct IGunFriends : public IUnknown
{
    virtual long __stdcall GetFriendsList(ULONG_PTR argument1) = 0;
    virtual long __stdcall FriendAdd(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    virtual long __stdcall FriendDelete(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    virtual long __stdcall GetIgnoredList(ULONG_PTR argument1) = 0;
    virtual long __stdcall IgnoredAdd(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    virtual long __stdcall IgnoredDelete(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // Sends GUN_TYPE_FLAGS.
    virtual long __stdcall Flags(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                 ULONG_PTR argument4) = 0;
    // Sends GUN_TYPE_WHERE_IS.
    virtual long __stdcall WhereIs(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // Sends GUN_TYPE_SET_LOC.
    virtual long __stdcall SetLoc(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // Sends GUN_TYPE_ACCEPT_ADD_FRIEND.
    virtual long __stdcall AcceptAddFriend(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
};

// {EEEEEE28}: the row helpers of the message layer.
struct IGunXml : public IUnknown
{
    // A row with copies of count texts.
    virtual long __stdcall CreateRow(unsigned long count, wchar_t* const* columns, Gun2::GUNServerRow** row) = 0;
    // Frees a row.
    virtual long __stdcall FreeRow(Gun2::GUNServerRow* row) = 0;
    // A copy of a row.
    virtual long __stdcall CopyRow(const Gun2::GUNServerRow* row, Gun2::GUNServerRow** copy) = 0;
};
