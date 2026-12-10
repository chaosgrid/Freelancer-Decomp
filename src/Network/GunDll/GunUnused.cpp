// The interfaces of the connection object the game never queries: HTTP request, account,
// chat, friends and the row helpers. QueryInterface hands them out as the original does; each
// method makes every test the original makes before its work starts (state, then arguments, in
// the original's order, with its results) and then returns E_NOTIMPL where the original would
// build and send a message, start a request or handle a row.
//
// Port-only form of: gundll.dll, IGunHttp, IGunAccount, IGunChat, IGunFriends, IGunXml.

#include "GunConnection.h"
#include "GunMessageFields.h"

#include "GunDll/Protocol.h"

// E_POINTER for a null first argument. The original then returns E_FAIL while a request runs;
// only a started request sets that flag, so it is never set here.
// Retail: 0x10002bb0
long __stdcall CGunConnection::Request(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR argument3,
                                       ULONG_PTR argument4)
{
    (void)argument2;
    (void)argument3;
    (void)argument4;
    if (argument1 == 0)
        return E_POINTER;
    return E_NOTIMPL;
}

// The account, chat and friends methods: GUN_E_NOTCONNECTED without a sink, then E_INVALIDARG
// for the null arguments named at the method. Arguments the original replaces with L"" when null
// are not tested.

// GUN_E_NOTINITIALIZED before Initialize, then the sink, then a null argument1.
// Retail: 0x100030f0
long __stdcall CGunConnection::Login(ULONG_PTR argument1, ULONG_PTR, ULONG_PTR)
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// Retail: 0x100031e0
long __stdcall CGunConnection::Logout(ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x10003270
long __stdcall CGunConnection::CreateAccount(ULONG_PTR argument1, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// Retail: 0x10003390
long __stdcall CGunConnection::ChangePassword(ULONG_PTR, ULONG_PTR, ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x10003490
long __stdcall CGunConnection::ChangePasswordFromHint(ULONG_PTR argument1, ULONG_PTR, ULONG_PTR, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x100035a0
long __stdcall CGunConnection::GetAccountStatus(ULONG_PTR argument1, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x10003640
long __stdcall CGunConnection::GetPasswordHint(ULONG_PTR argument1, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// Retail: 0x100036e0
long __stdcall CGunConnection::GetListOfRooms(ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x10003770
long __stdcall CGunConnection::JoinRoom(ULONG_PTR argument1, ULONG_PTR, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// Retail: 0x10003820
long __stdcall CGunConnection::LeaveRoom(ULONG_PTR, ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// Retail: 0x100038b0
long __stdcall CGunConnection::LeaveAllRooms(ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// Retail: 0x10003940
long __stdcall CGunConnection::GetUsersInRoom(ULONG_PTR, ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// Retail: 0x100039d0
long __stdcall CGunConnection::SendToRoom(ULONG_PTR, ULONG_PTR, ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x10003a70
long __stdcall CGunConnection::SendToUser(ULONG_PTR argument1, ULONG_PTR, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// Retail: 0x10003b20
long __stdcall CGunConnection::GetSquelchList(ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x10003bb0
long __stdcall CGunConnection::SquelchAdd(ULONG_PTR argument1, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// Retail: 0x10003c50
long __stdcall CGunConnection::SquelchDelete(ULONG_PTR, ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1, argument2 or argument4.
// Retail: 0x10003ce0
long __stdcall CGunConnection::CreateRoom(ULONG_PTR argument1, ULONG_PTR argument2, ULONG_PTR, ULONG_PTR argument4,
                                          ULONG_PTR, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    if (argument1 == 0 || argument2 == 0 || argument4 == 0)
        return E_INVALIDARG;
    return E_NOTIMPL;
}

// Retail: 0x10003da0
long __stdcall CGunConnection::RoomOwner(ULONG_PTR, ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument2.
// Retail: 0x10003e30
long __stdcall CGunConnection::AssignOwnership(ULONG_PTR, ULONG_PTR argument2, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument2 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// E_INVALIDARG for a null argument2.
// Retail: 0x10003ed0
long __stdcall CGunConnection::SetRoomTopic(ULONG_PTR, ULONG_PTR argument2, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument2 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// Retail: 0x10003f70
long __stdcall CGunConnection::SetRoomMode(ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument2.
// Retail: 0x10004010
long __stdcall CGunConnection::InviteUser(ULONG_PTR, ULONG_PTR argument2, ULONG_PTR, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument2 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// E_INVALIDARG for a null argument2.
// Retail: 0x100040c0
long __stdcall CGunConnection::KickOutUser(ULONG_PTR, ULONG_PTR argument2, ULONG_PTR, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument2 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// Retail: 0x10004170
long __stdcall CGunConnection::GetFriendsList(ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x10004200
long __stdcall CGunConnection::FriendAdd(ULONG_PTR argument1, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x100042a0
long __stdcall CGunConnection::FriendDelete(ULONG_PTR argument1, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// Retail: 0x10004340
long __stdcall CGunConnection::GetIgnoredList(ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x100043d0
long __stdcall CGunConnection::IgnoredAdd(ULONG_PTR argument1, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x10004470
long __stdcall CGunConnection::IgnoredDelete(ULONG_PTR argument1, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// Retail: 0x10004510
long __stdcall CGunConnection::Flags(ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument1.
// Retail: 0x100045b0
long __stdcall CGunConnection::WhereIs(ULONG_PTR argument1, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument1 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// Retail: 0x10004650
long __stdcall CGunConnection::SetLoc(ULONG_PTR, ULONG_PTR, ULONG_PTR)
{
    return m_Sink == nullptr ? GUN_E_NOTCONNECTED : E_NOTIMPL;
}

// E_INVALIDARG for a null argument2.
// Retail: 0x100046f0
long __stdcall CGunConnection::AcceptAddFriend(ULONG_PTR, ULONG_PTR argument2, ULONG_PTR)
{
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return argument2 == 0 ? E_INVALIDARG : E_NOTIMPL;
}

// The row helpers: the original forwards to the row functions of the message layer, which are
// rebuilt (GunMessageFields.cpp); their tests are made through the same function, GunIsRow.

// The original forwards to GunCreateRow, which tests nothing.
// Retail: 0x10006e40
long __stdcall CGunConnection::CreateRow(unsigned long, wchar_t* const*, Gun2::GUNServerRow**)
{
    return E_NOTIMPL;
}

// Through GunFreeRow: E_INVALIDARG for a null row or one without its 'ZONE' word; the original
// frees a valid row.
// Retail: 0x10006e60
long __stdcall CGunConnection::FreeRow(Gun2::GUNServerRow* row)
{
    if (!GunIsRow(reinterpret_cast<const GunRow*>(row)))
        return E_INVALIDARG;
    return E_NOTIMPL;
}

// Through GunCopyRow: E_INVALIDARG for an invalid row, then for a null copy; the original copies
// a valid row.
// Retail: 0x10006e70
long __stdcall CGunConnection::CopyRow(const Gun2::GUNServerRow* row, Gun2::GUNServerRow** copy)
{
    if (!GunIsRow(reinterpret_cast<const GunRow*>(row)))
        return E_INVALIDARG;
    if (copy == nullptr)
        return E_INVALIDARG;
    return E_NOTIMPL;
}
