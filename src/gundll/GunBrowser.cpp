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
#include "gun_protocol.h"
#include "text_or_empty.h"

// 0x10006bc0 (never called by the game).
long __stdcall CGunConnection::RequestViewList(unsigned long Cx)
{
    (void)Cx;
    if (Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return E_NOTIMPL;
}

// 0x10006c50 (never called by the game).
long __stdcall CGunConnection::RequestHeaderRow(unsigned long ViewId, unsigned long Cx)
{
    (void)ViewId;
    (void)Cx;
    if (Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return E_NOTIMPL;
}

// 0x10006ce0. Needs a sink only, not status 2: a request made while the handshake runs is sent.
// A null Str is sent as "" (0x10055024).
long __stdcall CGunConnection::RequestPage(unsigned long ViewId, unsigned long PageNo, unsigned long Num,
                                           const wchar_t* Str, unsigned long Cx)
{
    CGunPageMsg Request;
    if (Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    HRESULT Result = Request.Init(Cx, static_cast<int>(ViewId), static_cast<int>(PageNo), static_cast<int>(Num),
                                  TextOrEmpty(Str));
    if (Result >= 0)
        Result = SendGunMessage(&Request);
    return Result;
}

// 0x10006d90 (never called by the game).
long __stdcall CGunConnection::RequestRowPage(unsigned long ViewId, unsigned long RowId, unsigned long Num,
                                              const wchar_t* Str, unsigned long Cx)
{
    (void)ViewId;
    (void)RowId;
    (void)Num;
    (void)Str;
    (void)Cx;
    if (Sink == nullptr)
        return GUN_E_NOTCONNECTED;
    return E_NOTIMPL;
}
