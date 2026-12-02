// The COM surface of gundll.dll as its callers see it: the class id, the eight interfaces, the
// reader interface the caller implements, and the queue item and message bodies a reader
// receives.
//
// Every method is __stdcall with `this` first; "RET n" is the number of bytes the original's
// method pops, `this` included. Slots +0x00..+0x08 of every interface are QueryInterface, AddRef
// and Release (0x10001810 / 0x100017c0 / 0x100017e0, reached from the secondary interfaces
// through adjustor thunks 0x10001bd0..0x10001d10).
//
// Names: the original's own names are known only for IGunConnection, IGunHost, IGunBrowser,
// IGunConnection::ConnectStatus, Gun2::GUNQueueMessage and Gun2::IGUNQueueRead with its method
// Read (from decorated names and type information in the game's modules). Every other method
// name, the other interface and structure names (IGunHttp, IGunAccount, IGunFriends, IGunChat,
// IGunXml, GUNMessage, GUNResponse, GUNServerRow, GUNPageRes, IGunHostEnum) and the GUN_E_ names
// describe what the code does; they are not the original's.
//
// Retail: gundll.dll, COM class and interfaces (0x10001000..0x10001d1f, vtables 0x100492b4..
// 0x100493e0).

#pragma once

#include <windows.h>
#include <unknwn.h>

#include <cstddef>

// Class "GUN 2.0 API Object", class table 0x10050040, threading model "Both".
inline constexpr GUID CLSID_GunConnection = {0x76633332, 0x52a2, 0x4460, {0xb0, 0x89, 0x35, 0x41, 0xa8, 0x44, 0x3c, 0x9a}};

// Interface ids {EEEEEExx-85EA-40F7-8157-CD07A138B49F}; QueryInterface 0x10001810 maps each one
// to the vtable pointer at the object offset given.
// 21 at 0x1005012c, object +0x00 (vtable 0x100493e0).
inline constexpr GUID IID_IGunConnection = {0xeeeeee21, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// 22 at 0x1005011c, object +0x04 (vtable 0x100493d0): one HTTP request method; never queried by
// the game.
inline constexpr GUID IID_IGunHttp = {0xeeeeee22, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// 23 at 0x1005010c, object +0x08 (vtable 0x100493a8): account messages 0x2100..0x2106; never
// queried by the game.
inline constexpr GUID IID_IGunAccount = {0xeeeeee23, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// 24 at 0x100500ec, object +0x10 (vtable 0x10049320): friends messages 0x4100..0x410b; never
// queried by the game.
inline constexpr GUID IID_IGunFriends = {0xeeeeee24, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// 25 at 0x100500fc, object +0x0c (vtable 0x10049358): chat room messages 0x5100..0x5110; never
// queried by the game.
inline constexpr GUID IID_IGunChat = {0xeeeeee25, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// 26 at 0x100500dc, object +0x14 (vtable 0x100492e8).
inline constexpr GUID IID_IGunHost = {0xeeeeee26, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// 27 at 0x100500cc, object +0x18 (vtable 0x100492cc).
inline constexpr GUID IID_IGunBrowser = {0xeeeeee27, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
// 28 at 0x100500bc, object +0x1c (vtable 0x100492b4): three wrappers over the message layer;
// never queried by the game.
inline constexpr GUID IID_IGunXml = {0xeeeeee28, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};

namespace Gun2
{
    // A message object as a reader sees it (base constructor 0x1001c3f0). The library owns it
    // and deletes it after the reader returns (0x100073d0, vtable slot +0x04 with 1).
    struct GUNMessage
    {
        const void* const* vTable;     // +0x00 {Serialize, deleting destructor, Parse}
        unsigned char ready;          // +0x04 1 once filled by an Init function or by Parse
                                       // (0x1001c460); 1 for every message a reader receives
        unsigned char Pad_0x05[3];
        unsigned long type;            // +0x08 type code (gun_protocol.h), e.g. 0x7204
        void* document;                // +0x0c parsed document of a received message; a message
                                       // that has one is also sent from it (0x1001c4fe)
        char* text;                    // +0x10 UTF-8 text cached on the first send (0x1001c490)
        unsigned long textCapacity;    // +0x14 bytes allocated for Text
        unsigned long textLength;      // +0x18 bytes of Text, the terminating NUL included
    };

    // A response: the request's correlation value and the result (base vtable 0x1004a8c0,
    // both parsed as hexadecimal by 0x1001c8d0).
    struct GUNResponse : GUNMessage
    {
        unsigned long cx;              // +0x1c correlation value of the request
        HRESULT hr;                    // +0x20 result
    };

    // One row of a page as Freelancer reads it. The library builds a row from the attributes
    // of a <Row> element in document order (row object 0x1001c190: the column count, then one
    // text per column); Freelancer reads columns 1..5 without checking the count
    // (freelancer.exe 0x005ab590), in the order the list server sends them.
    struct GUNServerRow
    {
        unsigned long columnCount;     // +0x00 not read by freelancer.exe
        const wchar_t* rowID;          // +0x04 column 0; not read by freelancer.exe
        const wchar_t* name;           // +0x08 column 1, the host's GName (0x005ab76e)
        const wchar_t* description;    // +0x0c column 2, GameDesc (0x005ab7bd)
        const wchar_t* version;        // +0x10 column 3, GameV, read with _wtoi (0x005ab808)
        const wchar_t* gameOpts;       // +0x14 column 4, "ports:max:pw:pvp:new:sig:id" (0x005ab899)
        const wchar_t* address;        // +0x18 column 5, dotted IPv4 text (0x005ab819)
    };

    // PageRes 0x7204, the answer to IGunBrowser::RequestPage (vtable 0x10049ac4, parse
    // 0x1001a640, 0x38 bytes).
    struct GUNPageRes : GUNResponse
    {
        unsigned long rowCount;        // +0x24 number of <Row> children (Cnt is not read)
        GUNServerRow** rows;           // +0x28 RowCount rows; null when RowCount is 0
        unsigned long viewID;          // +0x2c Vid, 0 when absent
        unsigned long viewIndex;       // +0x30 VIdx, 0 when absent
        unsigned long viewTotal;       // +0x34 VTotal, 0 when absent
    };

    // The queue item passed to IGUNQueueRead::Read: the reader's copy of the item the
    // library posted to its event queue (0x1000cb20 posts {4, 1, 0, 0, message}).
    struct GUNQueueMessage
    {
        unsigned long Field_0x00;      // 4 in every item the library posts; bit 0 queues the
                                       // item at the front (0x1002f210); not read by readers
        unsigned long kind;            // +0x04 1 for a message (0 transport event, 2 host data
                                       // flush; those two never reach a reader)
        unsigned long Field_0x08;      // 0 in every posted item; not read by readers
        unsigned long size;            // +0x0c added to the queue's byte count (0x1002f210); 0
        GUNMessage* body;              // +0x10 the message, owned by the library
    };

    static_assert(sizeof(GUNMessage) == 0x1c, "message base footprint");
    static_assert(offsetof(GUNMessage, type) == 0x08, "message type code");
    static_assert(offsetof(GUNResponse, cx) == 0x1c && offsetof(GUNResponse, hr) == 0x20, "Cx, HR");
    static_assert(offsetof(GUNPageRes, rowCount) == 0x24 && offsetof(GUNPageRes, rows) == 0x28, "rows");
    static_assert(offsetof(GUNPageRes, viewTotal) == 0x34 && sizeof(GUNPageRes) == 0x38, "PageRes");
    static_assert(offsetof(GUNServerRow, name) == 0x08 && offsetof(GUNServerRow, address) == 0x18, "row");
    static_assert(sizeof(GUNQueueMessage) == 0x14 && offsetof(GUNQueueMessage, body) == 0x10, "item");
}

namespace Gun2
{
    // Implemented by the caller (DALib CGunWrapper, freelancer.exe CLoginMgr). Read runs on the
    // thread that calls IGunConnection::DispatchQueue (0x100073d0, the call at 0x10007400). The name is the
    // original's (freelancer.exe RTTI ".?AUIGUNQueueRead@Gun2@@", .data 0x00610748; the method
    // from DALib's export ?Read@CGunWrapper@@UAGJPAUGUNQueueMessage@Gun2@@@Z).
    struct IGUNQueueRead
    {
        // Slot +0x00, RET 8. The return value is passed back by the library and not tested.
        virtual long __stdcall Read(GUNQueueMessage* message) = 0;
    };
}

// Implemented by the caller of IGunHost::EnumPlayers / EnumProperties.
struct IGunHostEnum
{
    // Slot +0x00, called by 0x100059f0 for every player item: (player id, its "User" text).
    // A negative result stops the enumeration.
    virtual HRESULT __stdcall Player(unsigned long playerID, const wchar_t* userName) = 0;
    // Slot +0x04, called by 0x100059c0 for every property of an item: (name, value).
    virtual HRESULT __stdcall Property(const char* key, const wchar_t* value) = 0;
};

// {EEEEEE21}, vtable 0x100493e0, the object's primary interface (object +0x00).
struct IGunConnection : public IUnknown
{
    // Status written by GetStatus (object +0x40): 0 before the first Connect.
    enum ConnectStatus
    {
        STATUS_NONE = 0,
        STATUS_CONNECTING = 1,   // Connect returned E_PENDING; DirectPlay connect or handshake runs
        STATUS_CONNECTED = 2,    // ConInfoRes received (0x100072b0)
        STATUS_DISCONNECTED = 3, // Disconnect, or the session ended (0x10006ee0 event 2)
        STATUS_FAILED = 4,       // connect or handshake failed; GetLastError has the result
    };

    // +0x0c 0x10002880, RET 0x14: AppGuid is the DirectPlay application, GameVersion the
    // "GameV" text a host reports, Locale its "Locale" number, KeyName the text sent encrypted
    // in ConInfo. 0xC1120009 on a second call.
    virtual long __stdcall Initialize(GUID* appGUID, const wchar_t* gameVersion, unsigned long locale,
                                      const wchar_t* keyName) = 0;
    // +0x10 0x10002980, RET 0xc: 0xC1120008 before Initialize; E_PENDING (0x8000000A) when the
    // DirectPlay connect started (status 1).
    virtual long __stdcall Connect(const char* host, unsigned short port) = 0;
    // +0x14 0x10002aa0, RET 4: 0xC1120C08 when not connected; status 3.
    virtual long __stdcall Disconnect() = 0;
    // +0x18 0x10002af0, RET 8.
    virtual long __stdcall GetStatus(ConnectStatus* status) = 0;
    // +0x1c 0x10002b20, RET 4: the failure result (object +0x44) in status 4, else 0.
    virtual long __stdcall GetLastError() = 0;
    // +0x20 0x10002b50, RET 8: runs the transport and the event queue on the calling thread;
    // every message for the caller goes to Reader->Read. 0 when the queue is empty; S_FALSE (1)
    // when the handling of an item failed (a negative result of Reader->Read included): the
    // items behind it wait for the next call. 0xC1120008 before Initialize.
    virtual long __stdcall DispatchQueue(Gun2::IGUNQueueRead* reader) = 0;
    // +0x24 0x100016a0 (__thiscall, RET 4) is the object's deleting destructor, called by
    // Release; it is not part of the interface.
};

// {EEEEEE26}, vtable 0x100492e8 (object +0x14). Item 0 is the session, items 1..n are players;
// every change schedules one HostData message, sent by the next DispatchQueue (0x10005a40).
struct IGunHost : public IUnknown
{
    // +0x0c 0x10004790, RET 8: in this order, 0xC1120008 before IGunConnection::Initialize
    // (0x100047b5), E_INVALIDARG for a null or empty name (0x100047c9, 0x100047d8), 0xC1120009
    // while a session exists (0x100047e7).
    virtual long __stdcall CreateSession(const wchar_t* sessionName) = 0;
    // +0x10 0x10004b40, RET 4: 0xC112000F without a session.
    virtual long __stdcall DestroySession() = 0;
    // +0x14 0x10004eb0, RET 0xc: 0xC1120C02 when the id exists; E_INVALIDARG for id 0 or an
    // empty name.
    virtual long __stdcall AddPlayer(unsigned long playerID, const wchar_t* userName) = 0;
    // +0x18 0x10005160, RET 8: 0xC1120C01 when the id does not exist.
    virtual long __stdcall RemovePlayer(unsigned long playerID) = 0;
    // +0x1c 0x100052b0, RET 8: the number of items minus one.
    virtual long __stdcall GetPlayerCount(unsigned long* count) = 0;
    // +0x20 0x100052f0, RET 8: Enum->Player for every player item.
    virtual long __stdcall EnumPlayers(IGunHostEnum* gunHostEnum) = 0;
    // +0x24 0x100053a0, RET 0x10: ItemId 0 is the session. 0xC1120008 before
    // IGunConnection::Initialize and also while no session exists (0x100053c1); then E_INVALIDARG
    // for a null or empty key or a null value (0x100053e5); 0xC1120C03 for a read-only key of
    // item 0; 0xC1120C01 for an unknown item.
    virtual long __stdcall SetProperty(unsigned long itemID, const char* key, const wchar_t* value) = 0;
    // +0x28 0x10005500, RET 0x14: Size in characters.
    virtual long __stdcall GetProperty(unsigned long itemID, const char* key, wchar_t* buffer,
                                       unsigned long size) = 0;
    // +0x2c 0x10005610, RET 0xc: "GName" and "User" cannot be deleted.
    virtual long __stdcall DeleteProperty(unsigned long itemID, const char* key) = 0;
    // +0x30 0x10005750, RET 0xc: item 0 counts the connection's properties too.
    virtual long __stdcall GetPropertyCount(unsigned long itemID, unsigned long* count) = 0;
    // +0x34 0x10005830, RET 0xc: Enum->Property for every property of the item.
    virtual long __stdcall EnumProperties(unsigned long itemID, IGunHostEnum* gunHostEnum) = 0;
};

// {EEEEEE27}, vtable 0x100492cc (object +0x18). Each method sends one request; 0xC1120405 when
// not connected. The answer arrives at the reader with the same Cx.
struct IGunBrowser : public IUnknown
{
    // +0x0c 0x10006bc0, RET 8: ViewList 0x7102 -> ViewListRes 0x7202.
    virtual long __stdcall RequestViewList(unsigned long cx) = 0;
    // +0x10 0x10006c50, RET 0xc: HdrRow 0x7103 -> HdrRowRes 0x7203.
    virtual long __stdcall RequestHeaderRow(unsigned long viewID, unsigned long cx) = 0;
    // +0x14 0x10006ce0, RET 0x18: Page 0x7104 -> PageRes 0x7204. A null Str is sent as "".
    virtual long __stdcall RequestPage(unsigned long viewID, unsigned long pageNo, unsigned long num,
                                       const wchar_t* str, unsigned long cx) = 0;
    // +0x18 0x10006d90, RET 0x18: RowPg 0x7105 -> RowPgRes 0x7205.
    virtual long __stdcall RequestRowPage(unsigned long viewID, unsigned long rowID, unsigned long num,
                                          const wchar_t* str, unsigned long cx) = 0;
};

// The four interfaces the game never queries, and the row helpers. Their slot counts and the
// bytes each slot pops are the original's; the meaning of most arguments is not known, so they
// are given as ArgumentN (a number or a pointer).

// {EEEEEE22}, vtable 0x100493d0 (object +0x04).
struct IGunHttp : public IUnknown
{
    // +0x0c 0x10002bb0, RET 0x14: one HTTP GET on a thread of its own (WinINet); E_POINTER for a
    // null first argument, E_FAIL while a request runs.
    virtual long __stdcall Request(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                   ULONG_PTR argument4) = 0;
};

// {EEEEEE23}, vtable 0x100493a8 (object +0x08). Each method sends one account message;
// 0xC1120405 when not connected.
struct IGunAccount : public IUnknown
{
    // +0x0c 0x100030f0, RET 0x10: 0x2100.
    virtual long __stdcall Login(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // +0x10 0x100031e0, RET 8: 0x2101.
    virtual long __stdcall Logout(ULONG_PTR argument1) = 0;
    // +0x14 0x10003270, RET 0x18: 0x2102.
    virtual long __stdcall CreateAccount(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                         ULONG_PTR argument4, ULONG_PTR argument5) = 0;
    // +0x18 0x10003390, RET 0x10: 0x2103.
    virtual long __stdcall ChangePassword(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // +0x1c 0x10003490, RET 0x14: 0x2104.
    virtual long __stdcall ChangePasswordFromHint(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                                  ULONG_PTR argument4) = 0;
    // +0x20 0x100035a0, RET 0xc: 0x2105.
    virtual long __stdcall GetAccountStatus(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // +0x24 0x10003640, RET 0xc: 0x2106.
    virtual long __stdcall GetPasswordHint(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
};

// {EEEEEE25}, vtable 0x10049358 (object +0x0c). Each method sends one chat message 0x5100..
// 0x5110; 0xC1120405 when not connected.
struct IGunChat : public IUnknown
{
    // +0x0c 0x100036e0, RET 8.
    virtual long __stdcall GetListOfRooms(ULONG_PTR argument1) = 0;
    // +0x10 0x10003770, RET 0x10.
    virtual long __stdcall JoinRoom(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // +0x14 0x10003820, RET 0xc.
    virtual long __stdcall LeaveRoom(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // +0x18 0x100038b0, RET 8.
    virtual long __stdcall LeaveAllRooms(ULONG_PTR argument1) = 0;
    // +0x1c 0x10003940, RET 0xc.
    virtual long __stdcall GetUsersInRoom(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // +0x20 0x100039d0, RET 0x10.
    virtual long __stdcall SendToRoom(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // +0x24 0x10003a70, RET 0x10.
    virtual long __stdcall SendToUser(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // +0x28 0x10003b20, RET 8.
    virtual long __stdcall GetSquelchList(ULONG_PTR argument1) = 0;
    // +0x2c 0x10003bb0, RET 0xc.
    virtual long __stdcall SquelchAdd(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // +0x30 0x10003c50, RET 0xc.
    virtual long __stdcall SquelchDelete(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // +0x34 0x10003ce0, RET 0x1c.
    virtual long __stdcall CreateRoom(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                      ULONG_PTR argument4, ULONG_PTR argument5, ULONG_PTR argument6) = 0;
    // +0x38 0x10003da0, RET 0xc.
    virtual long __stdcall RoomOwner(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // +0x3c 0x10003e30, RET 0x10.
    virtual long __stdcall AssignOwnership(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // +0x40 0x10003ed0, RET 0x10: 0x510e.
    virtual long __stdcall SetRoomTopic(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // +0x44 0x10003f70, RET 0x14: 0x510d.
    virtual long __stdcall SetRoomMode(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                       ULONG_PTR argument4) = 0;
    // +0x48 0x10004010, RET 0x14.
    virtual long __stdcall InviteUser(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                      ULONG_PTR argument4) = 0;
    // +0x4c 0x100040c0, RET 0x14.
    virtual long __stdcall KickOutUser(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                       ULONG_PTR argument4) = 0;
};

// {EEEEEE24}, vtable 0x10049320 (object +0x10). Each method sends one friends message 0x4100..
// 0x410b; 0xC1120405 when not connected. The original's table has a 14th entry, NULL
// (0x10049354), behind the 13 methods.
struct IGunFriends : public IUnknown
{
    // +0x0c 0x10004170, RET 8.
    virtual long __stdcall GetFriendsList(ULONG_PTR argument1) = 0;
    // +0x10 0x10004200, RET 0xc.
    virtual long __stdcall FriendAdd(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // +0x14 0x100042a0, RET 0xc.
    virtual long __stdcall FriendDelete(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // +0x18 0x10004340, RET 8.
    virtual long __stdcall GetIgnoredList(ULONG_PTR argument1) = 0;
    // +0x1c 0x100043d0, RET 0xc.
    virtual long __stdcall IgnoredAdd(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // +0x20 0x10004470, RET 0xc.
    virtual long __stdcall IgnoredDelete(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // +0x24 0x10004510, RET 0x14: 0x4108.
    virtual long __stdcall Flags(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                 ULONG_PTR argument4) = 0;
    // +0x28 0x100045b0, RET 0xc: 0x4109.
    virtual long __stdcall WhereIs(ULONG_PTR argument1, ULONG_PTR argument2) = 0;
    // +0x2c 0x10004650, RET 0x10: 0x410a.
    virtual long __stdcall SetLoc(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
    // +0x30 0x100046f0, RET 0x10: 0x410b.
    virtual long __stdcall AcceptAddFriend(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3) = 0;
};

// {EEEEEE28}, vtable 0x100492b4 (object +0x1c): the row helpers of the message layer.
struct IGunXml : public IUnknown
{
    // +0x0c 0x10006e40, RET 0x10: 0x1001c190, a row with copies of Count texts.
    virtual long __stdcall CreateRow(unsigned long count, wchar_t* const* columns, Gun2::GUNServerRow** row) = 0;
    // +0x10 0x10006e60, RET 8: 0x1001c2a0, frees a row.
    virtual long __stdcall FreeRow(Gun2::GUNServerRow* row) = 0;
    // +0x14 0x10006e70, RET 0xc: 0x1001c2d0, a copy of a row.
    virtual long __stdcall CopyRow(const Gun2::GUNServerRow* row, Gun2::GUNServerRow** copy) = 0;
};
