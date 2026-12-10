// The browser side of the connection object: the server list requests. Each sends one request
// with the caller's Cx; the answer reaches the reader as a message of type 0x72xx.
//
// RequestPage is the only request the game sends. The other three need message classes outside
// the rebuilt set (ViewList 0x7102, HdrRow 0x7103, RowPg 0x7105): they check the original's
// precondition and return E_NOTIMPL.
//
// Retail: gundll.dll, CGunConnection browser methods.

#include "GunConnection.h"

#include "GunMessages.h"
#include "GunDll/Protocol.h"
#include "Port/TextOrEmpty.h"

// Never called by the game.
// Retail: 0x10006bc0
long __stdcall CGunConnection::RequestViewList(unsigned long cx)
{
    (void)cx;
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return E_NOTIMPL;
}

// Never called by the game.
// Retail: 0x10006c50
long __stdcall CGunConnection::RequestHeaderRow(unsigned long viewID, unsigned long cx)
{
    (void)viewID;
    (void)cx;
    if (m_Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return E_NOTIMPL;
}

// Needs a sink only, not STATUS_CONNECTED: a request made while the handshake runs is sent.
// A null str is sent as "".
// Retail: 0x10006ce0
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

// Never called by the game.
// Retail: 0x10006d90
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
