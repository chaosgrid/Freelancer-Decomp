// The network sink between a connection and its transport: the connection sends through it, and
// the transport reports to it (connect result, received data, disconnect), which turns each
// report into an item of the connection's event queue. The client glue joins the sink to one
// DirectPlay client and its transport queue, which the connection pumps.
//
// The connection keeps the sink of its current DirectPlay connection and deletes it through
// this base class, whose destructor is not virtual (0x10006f77 calls 0x10008920 directly). The
// six callback slots are pure in the base (vtable 0x10049608, all _purecall); the derived sink
// has vtable 0x10049620.
//
// Retail: gundll.dll, client glue 0x100080d0..0x1000846f and 0x10008c00..0x10008dbf, sink base
// 0x10008900..0x100089df, derived sink 0x1000c960..0x1000cb9f.

#pragma once

#include "GunNetClient.h"
#include "GunNetQueue.h"
#include "GunNetShared.h"

#include <windows.h>

#include <cstddef>

class CGunEndpoint;
class CGunEventQueue;
class CNetSinkBase;

// A transport event as the derived sink posts it (Size 0x0c, copied by the queue): kind 0 the
// connection is up, 1 it could not be made, 2 it ended (0x1000c9e0: 1 when Result < 0, else 0;
// 0x1000ca80: 2).
enum EGunTransportEvent : unsigned long
{
    GunTransport_Connected = 0,
    GunTransport_ConnectFailed = 1,
    GunTransport_Disconnected = 2,
    // Port-only: posted by the connection's Disconnect for the sink it closed, behind every event
    // of that sink; the sink is deleted when it is handled.
    GUN_TRANSPORT_SINK_RELEASED = 5,
};

struct FGunTransportEvent
{
    unsigned long Kind;     // +0x00 EGunTransportEvent
    CNetSinkBase* Sink;     // +0x04 the sink that reported it
    HRESULT Result;         // +0x08 connect result, or the reason of the end
};

static_assert(sizeof(FGunTransportEvent) == 0x0c, "transport event");

class CNetSinkBase
{
public:
    // 0x10008900: every field zero.
    CNetSinkBase();
    // 0x10008920: frees Field_0x04 (operator delete, no destructor).
    ~CNetSinkBase();

    // Slot +0x00 (__thiscall): a new sink for the same queue (0x1000c980).
    virtual CNetSinkBase* Clone() = 0;
    // Slot +0x04: the connect result (0x1000c9e0).
    virtual HRESULT __stdcall OnConnectResult(HRESULT Result) = 0;
    // Slot +0x08 (0x1000ca30).
    virtual HRESULT __stdcall Slot_0x08(unsigned long Value) = 0;
    // Slot +0x0c: received bytes, a 16-bit length (0x1000cb20).
    virtual HRESULT __stdcall OnReceive(const char* Data, unsigned long Length) = 0;
    // Slot +0x10: the connection ended (0x1000ca80).
    virtual HRESULT __stdcall OnDisconnected(HRESULT Reason) = 0;
    // Slot +0x14 (0x1000cad0).
    virtual HRESULT __stdcall Slot_0x14(unsigned long Value) = 0;

    // 0x10008940: Endpoint->Append, then Endpoint->Flush. 0xC1120405 without an endpoint or when
    // the flush fails; the append's result when it fails.
    HRESULT __stdcall Send(const char* Bytes, unsigned long Length);
    // 0x10008980: the glue's Close (from the caller); without a glue, the client's Close after
    // the three pointers are cleared; S_OK without either.
    HRESULT __stdcall Close();
    // 0x100089c0: the glue's Pump. 0xC1120008 without a glue, else S_OK.
    HRESULT __stdcall Pump();

    void* Field_0x04;              // +0x04 freed by the destructor
    CGunEndpoint* Endpoint;        // +0x08 null once the transport is closed
    void* Field_0x0c;              // +0x0c an object whose slot +0x20 the close (0x10008980) calls
};

static_assert(sizeof(CNetSinkBase) == 0x10, "CNetSinkBase footprint");

// The sink of a connection (0x14 bytes, vtable 0x10049620). Field_0x04 is the glue, Field_0x0c
// the DirectPlay client (CGunDP8Transport). Every report becomes a transport event posted to
// Queue as {0, 0, 0, 0x0c, &event}; received data becomes a message posted as {4, 1, 0, 0,
// message}.
class CNetSink : public CNetSinkBase
{
public:
    // 0x1000c960
    explicit CNetSink(CGunEventQueue* Queue);

    // 0x1000c980: a new sink for the same queue; null when memory runs out.
    CNetSinkBase* Clone() override;
    // 0x1000c9e0: event {1 when Result < 0, else 0; this; Result}. Returns the post's result.
    HRESULT __stdcall OnConnectResult(HRESULT Result) override;
    // 0x1000ca30: event {3, this, 0}; Value is not used.
    HRESULT __stdcall Slot_0x08(unsigned long Value) override;
    // 0x1000cb20: Data parsed into a message (GunParseMessage) and posted; the message is deleted
    // when the post fails. Returns the parse's or the post's result.
    HRESULT __stdcall OnReceive(const char* Data, unsigned long Length) override;
    // 0x1000ca80: event {2, this, Reason}.
    HRESULT __stdcall OnDisconnected(HRESULT Reason) override;
    // 0x1000cad0: event {4, this, Value}.
    HRESULT __stdcall Slot_0x14(unsigned long Value) override;

    CGunEventQueue* Queue;         // +0x10 the connection's event queue
};

static_assert(sizeof(CNetSink) == 0x14, "CNetSink footprint");

// The connection's COM initialisation object (+0x38, 3 bytes, 0x10008070): its first byte says
// that the library's allocator exists, the second that CoInitializeEx succeeded. Its functions
// belong with the connection object.
struct FGunComInit
{
    unsigned char bAllocatorReady;   // +0x00
    unsigned char bComInitialized;   // +0x01
    unsigned char Field_0x02;        // +0x02
};

// .data 0x1005502c: the instance GUID of every connect; always GUID_NULL (any instance): nothing
// writes it (the hosting path only compares with it, 0x10031d4f, 0x10035bc1).
extern GUID GGunInstanceGuid;

// The glue between a sink and its DirectPlay client (0x24 bytes, vtable 0x1004956c, interfaces at
// +0x10, +0x14, +0x18). It exists from Connect until its own Close or Pump deletes it.
//
// The transport queue is popped only by Pump (from the connection's DispatchQueue) and by Close.
// A Close that comes while Pump runs (a connect failure or the end of the session reported from
// the queue) only marks the glue; Pump then drains the queue, deletes the client (which closes
// DirectPlay) and frees the glue.
class CNetClientGlue
{
public:
    // The transport's callbacks (+0x10).
    class FCallbacks : public CGunNetCallbacks
    {
    public:
        CNetClientGlue* Glue();
        unsigned long __stdcall OnReceive(const unsigned char* Data, CGunDP8Client* Client,
                                          FGunRecordContext* RecordContext, unsigned long Length,
                                          unsigned long Context, unsigned long Time) override;
        void __stdcall OnConnectComplete(unsigned long AsyncHandle, unsigned long Result, CGunRecordReader* ReplyData,
                                         unsigned long Context) override;
        void __stdcall OnEnumHostsResponse(FGunHostPort Host, void* UserContext, CGunRecordReader* ResponseData,
                                           const wchar_t* SessionName, GUID Instance, GUID Application,
                                           unsigned long RoundTrip, unsigned long Context) override;
        void __stdcall OnBeforeSend(CGunEndpoint* Endpoint, DWORD** HandleOut, unsigned char** Data,
                                    unsigned long* Size, unsigned long Capacity, CGunDP8Client* Client) override;
        bool __stdcall OnReceiveFilter(unsigned char** Data, unsigned long* Size, unsigned long Context) override;
        void __stdcall Slot_0x14(unsigned long Arg1, unsigned long Arg2, unsigned long Arg3,
                                 unsigned long Arg4) override;
        void __stdcall OnSendComplete(unsigned long Result, unsigned long AsyncHandle, unsigned long SendTime,
                                      unsigned long HeaderWord, unsigned long Context) override;
        void __stdcall OnTerminateSession(unsigned long Reason, CGunRecordReader* TerminateData,
                                          unsigned long Context) override;
        void __stdcall OnClockRecord(unsigned long State, const unsigned char* Record, CGunRecordReader* Data) override;
        void __stdcall OnLatency(unsigned long Value) override;
    };

    // The transport queue's handler (+0x14, vtable 0x10049540).
    class FQueueHandler : public CGunQueueHandler
    {
    public:
        CNetClientGlue* Glue();
        // 0x10008d90: items of kind 50000 / 50001 to the client's HandleEvent (context 0). S_OK.
        HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage* Item) override;
    };

    // The receiver of records in reply data (+0x18, vtable 0x1004953c).
    class FReplySink : public CGunRecordSink
    {
    public:
        CNetClientGlue* Glue();
        // 0x10008d50: the record to the sink's OnReceive with the 16-bit length; the length is
        // returned.
        unsigned long __stdcall OnRecord(const unsigned char* Record, CGunDP8Client* Client,
                                         FGunRecordContext* Context, unsigned long Length,
                                         unsigned long Time) override;
    };

    // 0x100080d0: a glue, a transport queue and a DirectPlay client connecting to Host:Port for
    // Application, with Sink attached (Sink->Field_0x04 the glue, Sink->Endpoint the server's
    // endpoint, Sink->Field_0x0c the client). The endpoint sends guaranteed and flushes when
    // full. S_OK, or 0xC1120401 for any failure (also without the allocator).
    static HRESULT __stdcall Create(const FGunComInit* ComInit, const char* Host, unsigned long Port, GUID Application,
                                    CNetSinkBase* Sink);

    // Slot +0x00, 0x10008340.
    virtual HRESULT Close(bool bFromTransport);
    // Slot +0x04, 0x100083f0: pops the transport queue until it is empty. 0xC1120008 without a
    // queue, else S_OK.
    virtual HRESULT Pump();

    CNetSinkBase* Sink;            // +0x04
    CGunQueue* Queue;              // +0x08 the transport queue
    bool bPumping;                 // +0x0c
    bool bCloseRequested;          // +0x0d
    bool bClosed;                  // +0x0e
    unsigned char Pad_0x0f;
    FCallbacks Callbacks;          // +0x10
    FQueueHandler QueueHandler;    // +0x14
    FReplySink ReplySink;          // +0x18
    CGunDP8Client* Client;         // +0x1c
    DWORD ConnectHandle;           // +0x20 an async connect handle; 0 (the client connects synchronously)
};

static_assert(offsetof(CNetClientGlue, Callbacks) == 0x10 && offsetof(CNetClientGlue, Client) == 0x1c, "glue");
static_assert(sizeof(CNetClientGlue) == 0x24, "CNetClientGlue footprint");
