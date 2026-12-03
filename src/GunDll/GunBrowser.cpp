// The browser side of the connection object: the server list requests. Each sends one request
// with the caller's Cx; the answer reaches the reader as a message of type 0x72xx.
//
// RequestPage is the only request the game sends. The other three need message classes outside
// the rebuilt set (ViewList 0x7102, HdrRow 0x7103, RowPg 0x7105): they check the original's
// precondition and return E_NOTIMPL.
//
// Retail: gundll.dll, CGunConnection browser methods (0x10006bc0..0x10006e3c).

#include "GunConnection.h"

#include "GunMessages.h"
#include "GunDll/Protocol.h"
#include "Port/TextOrEmpty.h"

// 0x10006bc0 (never called by the game).
long __stdcall CGunConnection::RequestViewList(unsigned long cx)
{
    (void)cx;
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return E_NOTIMPL;
}

// 0x10006c50 (never called by the game).
long __stdcall CGunConnection::RequestHeaderRow(unsigned long viewID, unsigned long cx)
{
    (void)viewID;
    (void)cx;
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return E_NOTIMPL;
}

// 0x10006ce0. Needs a sink only, not status 2: a request made while the handshake runs is sent.
// A null Str is sent as "" (0x10055024).
long __stdcall CGunConnection::RequestPage(unsigned long viewID, unsigned long pageNo, unsigned long num,
                                           const wchar_t* str, unsigned long cx)
{
    CGunPageMsg request;
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    HRESULT result = request.Init(cx, (int)viewID, (int)pageNo, (int)num,
                                  TextOrEmpty(str));
    if (result >= 0)
        result = SendGunMessage(&request);
    return result;
}

// 0x10006d90 (never called by the game).
long __stdcall CGunConnection::RequestRowPage(unsigned long viewID, unsigned long rowID, unsigned long num,
                                              const wchar_t* str, unsigned long cx)
{
    (void)viewID;
    (void)rowID;
    (void)num;
    (void)str;
    (void)cx;
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return E_NOTIMPL;
}
