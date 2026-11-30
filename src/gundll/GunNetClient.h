// The DirectPlay 8 client transport: one IDirectPlay8Client, its message handler that runs on
// DirectPlay's threads, and the processing of the handler's messages on the dispatching thread.
//
// Threads. DirectPlay calls MessageHandler (0x10030d50) on its own threads; the handler only
// copies the message (RECEIVE: the 0x18-byte structure, the buffer itself kept with
// DPNSUCCESS_PENDING; CONNECT_COMPLETE and TERMINATE_SESSION: the structure and its data in one
// allocator block) and posts it to the transport queue. SEND_COMPLETE frees the sent buffer there
// at once. Everything else happens when the queue is popped on the thread that pumps the glue
// (IGunConnection::DispatchQueue, or the glue's Close): HandleEvent (0x1002fc00) parses the
// received records and returns the buffer with ReturnBuffer, reports connect results and the end
// of the session. No critical section of its own: the queue's spin lock guards the list, and
// inside it the shared link pool's lock (0x1005504c) is taken for a link.
//
// Retail: gundll.dll, CDP8Client (0x1002f850..0x10031050; vtables 0x1004aeb8, 0x1004aeb0,
// 0x1004aeac).

#pragma once

#include "GunNetShared.h"

#include <windows.h>

#include <cstddef>

namespace Gun2
{
    struct GUNQueueMessage;
}

class CGunAllocator;
class CGunClientEndpoint;
class CGunEndpoint;
class CGunQueue;
class CGunRecordReader;
struct IDirectPlay8Client;
struct _BUFFERDESC;

// The kinds of the transport queue's items (0x10030d91): a RECEIVE, any other DirectPlay message.
constexpr unsigned long GunTransport_Receive = 50000;
constexpr unsigned long GunTransport_Message = 50001;

// Host and port of a connect, passed by value (0x100081ca): the IPv4 bytes used when Host is
// null, then the port.
struct FGunHostPort
{
    unsigned char Address[4];  // +0x00
    unsigned short Port;       // +0x04
    unsigned short Pad;
};

static_assert(sizeof(FGunHostPort) == 8, "host and port");

// The transport's callbacks (the glue's interface at +0x10, vtable 0x10049544), all __stdcall and
// called on the dispatching thread except where noted. Context is HandleEvent's third argument (0
// from the glue).
class CGunNetCallbacks
{
public:
    // +0x00 0x10008d10 (RET 0x1c): application data; returns the bytes taken in its low 16 bits.
    virtual unsigned long __stdcall OnReceive(const unsigned char* Data, CGunDP8Client* Client,
                                              FGunRecordContext* RecordContext, unsigned long Length,
                                              unsigned long Context, unsigned long Time) = 0;
    // +0x04 0x10008c00 (RET 0x14): Result 0 connected, 1 failed, 2 refused by the host.
    virtual void __stdcall OnConnectComplete(unsigned long AsyncHandle, unsigned long Result,
                                             CGunRecordReader* ReplyData, unsigned long Context) = 0;
    // +0x08 0x100082c0 (RET 0x40): nothing.
    virtual void __stdcall OnEnumHostsResponse(FGunHostPort Host, void* UserContext, CGunRecordReader* ResponseData,
                                               const wchar_t* SessionName, GUID Instance, GUID Application,
                                               unsigned long RoundTrip, unsigned long Context) = 0;
    // +0x0c 0x100082d0 (RET 0x1c): before a send, may replace the data; nothing.
    virtual void __stdcall OnBeforeSend(CGunEndpoint* Endpoint, DWORD** HandleOut, unsigned char** Data,
                                        unsigned long* Size, unsigned long Capacity, CGunDP8Client* Client) = 0;
    // +0x10 0x100082e0 (RET 0x10): before the records of a RECEIVE, may replace the data; true.
    virtual bool __stdcall OnReceiveFilter(unsigned char** Data, unsigned long* Size, unsigned long Context) = 0;
    // +0x14 0x100082f0 (RET 0x14): nothing; never called by the client.
    virtual void __stdcall Slot_0x14(unsigned long Arg1, unsigned long Arg2, unsigned long Arg3,
                                     unsigned long Arg4) = 0;
    // +0x18 0x10008300 (RET 0x18): a queued SEND_COMPLETE; nothing.
    virtual void __stdcall OnSendComplete(unsigned long Result, unsigned long AsyncHandle, unsigned long SendTime,
                                          unsigned long HeaderWord, unsigned long Context) = 0;
    // +0x1c 0x10008c90 (RET 0x10): the session ended; Reason 0..3.
    virtual void __stdcall OnTerminateSession(unsigned long Reason, CGunRecordReader* TerminateData,
                                              unsigned long Context) = 0;
    // +0x20 0x10008320 (RET 0x10): a clock record; nothing.
    virtual void __stdcall OnClockRecord(unsigned long State, const unsigned char* Record,
                                         CGunRecordReader* Data) = 0;
    // +0x24 0x10008330 (RET 8): a latency measurement; nothing.
    virtual void __stdcall OnLatency(unsigned long Value) = 0;
};

// The transport's main interface (vtable 0x1004aeb8, 21 slots, __stdcall).
class CGunDP8Transport
{
public:
    // +0x00 0x100303c0: the send interface of the first endpoint, null without one.
    virtual CGunEndpoint* __stdcall GetServerEndpoint() = 0;
    // +0x04 0x100303e0
    virtual HRESULT __stdcall AddEndpoint(CGunEndpoint** Endpoint) = 0;
    // +0x08 0x10030410
    virtual void __stdcall RemoveEndpoint(CGunEndpoint* Endpoint) = 0;
    // +0x0c 0x10030040
    virtual void* __stdcall GetGlue() = 0;
    // +0x10 0x10030980: 2.
    virtual unsigned long __stdcall GetKind() = 0;
    // +0x14 0x10030990
    virtual unsigned long __stdcall GetLocalPlayerId() = 0;
    // +0x18 0x10030370
    virtual HRESULT __stdcall GetConnectionInfo(void* Info) = 0;
    // +0x1c 0x100303b0: E_FAIL.
    virtual HRESULT __stdcall NotSupported(void* Argument) = 0;
    // +0x20 0x100302e0
    virtual HRESULT __stdcall Close(unsigned long Unused) = 0;
    // +0x24 0x10030940
    virtual HRESULT __stdcall GetSendQueueInfo(DWORD* Messages, DWORD* Bytes, unsigned long Priority) = 0;
    // +0x28 0x1002fc00
    virtual HRESULT __stdcall HandleEvent(Gun2::GUNQueueMessage* Item, unsigned long Context) = 0;
    // +0x2c 0x10030060
    virtual HRESULT __stdcall EnumHosts(void* Arg1, void* Arg2, void** AsyncOut, void* Arg4, void* Arg5) = 0;
    // +0x30 0x10030160
    virtual HRESULT __stdcall CancelEnum(DWORD Handle) = 0;
    // +0x34 0x10030180
    virtual HRESULT __stdcall Connect(const char* Host, FGunHostPort HostPort, const GUID* Application,
                                      const GUID* Instance, void** AsyncOut, DWORD* HandleOut) = 0;
    // +0x38 0x10030310
    virtual void __stdcall Destroy() = 0;
    // +0x3c 0x10030330
    virtual HRESULT __stdcall CancelSend(DWORD Handle) = 0;
    // +0x40 0x10030350
    virtual HRESULT __stdcall CancelConnect(DWORD Handle) = 0;
    // +0x44 0x10030050
    virtual void __stdcall SetGlue(void* Glue) = 0;
    // +0x48 0x1002fa40
    virtual HRESULT __stdcall Init() = 0;
    // +0x4c 0x10030430 / +0x50 0x10030440: 0.0.
    virtual double __stdcall GetTimeA() = 0;
    virtual double __stdcall GetTimeB() = 0;
};

// The send interface (client +0x04, vtable 0x1004aeb0).
class CGunDP8Sender
{
public:
    // 0x1002fab0 (RET 0x1c)
    virtual HRESULT __stdcall SendBuffer(CGunClientEndpoint* Endpoint, const _BUFFERDESC* Buffer, unsigned long Capacity,
                                         unsigned long Timeout, unsigned long Flags, unsigned long HeaderWord) = 0;
};

// The interface of asynchronous operations (client +0x08, vtable 0x1004aeac).
class CGunDP8AsyncSink
{
public:
    // 0x1002fba0 (RET 0xc)
    virtual HRESULT __stdcall OnAsyncOp(void* Argument, void* Operation) = 0;
};

// A connect or enumeration request (0x3c bytes; on the stack of Connect, 0x10030180).
struct FGunConnectRequest
{
    unsigned long Kind;            // +0x00 2 connect, 0 enumeration
    const void* UserData;          // +0x04 Connect's user connect data: null
    unsigned short UserDataSize;   // +0x08 0
    unsigned short Pad_0x0a;
    const char* Host;              // +0x0c
    GUID Application;              // +0x10
    GUID Instance;                 // +0x20
    DWORD* HandleOut;              // +0x30 receives the connect's async handle when not null
    FGunHostPort HostPort;         // +0x34
};

static_assert(sizeof(FGunConnectRequest) == 0x3c && offsetof(FGunConnectRequest, HostPort) == 0x34, "request");

class CGunDP8Client : public CGunDP8Transport, public CGunDP8Sender, public CGunDP8AsyncSink
{
public:
    // 0x10030fd0: a new client and its DirectPlay object (Init). E_INVALIDARG when an argument is
    // null, E_OUTOFMEMORY, or Init's result (the client deleted then). *Client is always written.
    static HRESULT __stdcall Create(CGunDP8Client** Client, CGunAllocator* Allocator, CGunNetCallbacks* Callbacks,
                                    CGunQueue* Queue);

    // 0x1002f850: AddRefs Allocator and Queue and adds the server's endpoint.
    CGunDP8Client(CGunAllocator* Allocator, CGunNetCallbacks* Callbacks, CGunQueue* Queue);
    // 0x1002f920: deletes the endpoints, closes DirectPlay (Close), releases DirectPlay, the
    // allocator and the queue, and calls timeEndPeriod(1).
    ~CGunDP8Client();

    // 0x10030610 (__thiscall): the addresses, the local port probe, the DirectPlay connect.
    HRESULT DoConnect(FGunConnectRequest* Request);
    // 0x100308f0 (__thiscall): a latency probe answered: the round trip averaged in.
    void OnLatencyProbe(unsigned long Value);
    // 0x100309a0 (__thiscall): DPN_MSGID_CREATE_PLAYER's player id kept.
    void OnCreatePlayer(const void* Message);
    // 0x100309b0 (__thiscall): a clock record.
    void OnClockRecord(const FGunClockRecord* Record);
    // 0x10030450 (__fastcall)
    CGunQueue* GetQueue();
    // 0x10030c80: nothing (called with 3000 and -1).
    static void __stdcall NoOp(unsigned long Value);

    // 0x10030d50: DirectPlay's message handler (PFNDPNMESSAGEHANDLER), on DirectPlay's threads.
    static HRESULT WINAPI MessageHandler(void* Context, DWORD MessageId, void* Message);

    CGunEndpoint* __stdcall GetServerEndpoint() override;
    HRESULT __stdcall AddEndpoint(CGunEndpoint** Endpoint) override;
    void __stdcall RemoveEndpoint(CGunEndpoint* Endpoint) override;
    void* __stdcall GetGlue() override;
    unsigned long __stdcall GetKind() override;
    unsigned long __stdcall GetLocalPlayerId() override;
    HRESULT __stdcall GetConnectionInfo(void* Info) override;
    HRESULT __stdcall NotSupported(void* Argument) override;
    HRESULT __stdcall Close(unsigned long Unused) override;
    HRESULT __stdcall GetSendQueueInfo(DWORD* Messages, DWORD* Bytes, unsigned long Priority) override;
    HRESULT __stdcall HandleEvent(Gun2::GUNQueueMessage* Item, unsigned long Context) override;
    HRESULT __stdcall EnumHosts(void* Arg1, void* Arg2, void** AsyncOut, void* Arg4, void* Arg5) override;
    HRESULT __stdcall CancelEnum(DWORD Handle) override;
    HRESULT __stdcall Connect(const char* Host, FGunHostPort HostPort, const GUID* Application, const GUID* Instance,
                              void** AsyncOut, DWORD* HandleOut) override;
    void __stdcall Destroy() override;
    HRESULT __stdcall CancelSend(DWORD Handle) override;
    HRESULT __stdcall CancelConnect(DWORD Handle) override;
    void __stdcall SetGlue(void* Glue) override;
    HRESULT __stdcall Init() override;
    double __stdcall GetTimeA() override;
    double __stdcall GetTimeB() override;
    HRESULT __stdcall SendBuffer(CGunClientEndpoint* Endpoint, const _BUFFERDESC* Buffer, unsigned long Capacity,
                                 unsigned long Timeout, unsigned long Flags, unsigned long HeaderWord) override;
    HRESULT __stdcall OnAsyncOp(void* Argument, void* Operation) override;

    IDirectPlay8Client* DirectPlay;        // +0x0c
    CGunAllocator* Allocator;              // +0x10
    CGunNetCallbacks* Callbacks;           // +0x14 the glue's interface
    CGunQueue* Queue;                      // +0x18 the transport queue
    FGunEndpointList Endpoints;            // +0x1c the server's endpoint
    unsigned long RoundTrip;               // +0x28 averaged round trip in ms
    unsigned long Field_0x2c;
    double ClockOffset;                    // +0x30 changed by the second half of a measurement
    void* Glue;                            // +0x38
    FGunRecordContext RecordContext;       // +0x3c {0, this}
    unsigned long LocalPlayerId;           // +0x44
    unsigned char bClockPending;           // +0x48 between the two halves of a measurement
    unsigned char Pad_0x49[7];
    double ClockStart;                     // +0x50 the clock at the first half
};

static_assert(offsetof(CGunDP8Client, DirectPlay) == 0x0c && offsetof(CGunDP8Client, Endpoints) == 0x1c, "client");
static_assert(offsetof(CGunDP8Client, ClockOffset) == 0x30 && offsetof(CGunDP8Client, RecordContext) == 0x3c,
              "client clock");
static_assert(offsetof(CGunDP8Client, bClockPending) == 0x48 && sizeof(CGunDP8Client) == 0x58, "CGunDP8Client footprint");
