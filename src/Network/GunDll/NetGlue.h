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

#include "GunDP8Client.h"
#include "GunEventQueue.h"
#include "GunNetShared.h"

#include <windows.h>

#include <cstddef>

class CGunEndpoint;
class CGunEventQueue;
class CNetSinkBase;

// A transport event as the derived sink posts it (Size 0x0c, copied by the queue): kind 0 the
// connection is up, 1 it could not be made, 2 it ended (0x1000c9e0: 1 when Result < 0, else 0;
// 0x1000ca80: 2).
enum GunTransportEventType : unsigned long
{
    GUN_TRANSPORT_CONNECTED = 0,
    GUN_TRANSPORT_CONNECT_FAILED = 1,
    GUN_TRANSPORT_DISCONNECTED = 2,
    // Port-only: posted by the connection's Disconnect for the sink it closed, behind every event
    // of that sink; the sink is deleted when it is handled.
    GUN_TRANSPORT_SINK_RELEASED = 5,
};

// Retail size 0xc.
struct GunTransportEvent
{
    unsigned long Kind;     // +0x00 GunTransportEventType
    CNetSinkBase* Sink;     // +0x04 the sink that reported it
    HRESULT Result;         // +0x08 connect result, or the reason of the end
};

// The transport event {Kind, Sink, Result} posted to Queue as {0, 0, 0, 0x0c, &event}, copied by
// the queue (the derived sink's reports, 0x1000c9e0..0x1000cb1a, and the connection's port-only
// GUN_TRANSPORT_SINK_RELEASED). Returns the post's result.
HRESULT GunPostTransportEvent(CGunEventQueue* queue, unsigned long kind, CNetSinkBase* sink, HRESULT result);

// Retail size 0x10.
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
    virtual HRESULT __stdcall OnConnectResult(HRESULT result) = 0;
    // Slot +0x08 (0x1000ca30).
    virtual HRESULT __stdcall Slot_0x08(unsigned long value) = 0;
    // Slot +0x0c: received bytes, a 16-bit length (0x1000cb20).
    virtual HRESULT __stdcall OnReceive(const char* data, unsigned long length) = 0;
    // Slot +0x10: the connection ended (0x1000ca80).
    virtual HRESULT __stdcall OnDisconnected(HRESULT reason) = 0;
    // Slot +0x14 (0x1000cad0).
    virtual HRESULT __stdcall Slot_0x14(unsigned long value) = 0;

    // 0x10008940: Endpoint->Append, then Endpoint->Flush. 0xC1120405 without an endpoint or when
    // the flush fails; the append's result when it fails.
    HRESULT __stdcall Send(const char* bytes, unsigned long length);
    // 0x10008980: the glue's Close (from the caller); without a glue, the client's Close after
    // the three pointers are cleared; S_OK without either.
    HRESULT __stdcall Close();
    // 0x100089c0: the glue's Pump. 0xC1120008 without a glue, else S_OK.
    HRESULT __stdcall Pump();

    // Field_0x04: the glue.
    void SetGlue(void* glue) { Field_0x04 = glue; }
    // The endpoint and the client (Field_0x0c) of an opened transport.
    void AttachTransport(CGunEndpoint* endpoint, void* client)
    {
        m_Endpoint = endpoint;
        Field_0x0c = client;
    }
    // Clears the glue, the endpoint and the client.
    void ClearTransport()
    {
        Field_0x04 = nullptr;
        m_Endpoint = nullptr;
        Field_0x0c = nullptr;
    }

private:
    void* Field_0x04;              // +0x04 freed by the destructor
    CGunEndpoint* m_Endpoint;        // +0x08 null once the transport is closed
    void* Field_0x0c;              // +0x0c an object whose slot +0x20 the close (0x10008980) calls
};

// The sink of a connection (0x14 bytes, vtable 0x10049620). Field_0x04 is the glue, Field_0x0c
// the DirectPlay client (CGunDP8Transport). Every report becomes a transport event posted to
// Queue as {0, 0, 0, 0x0c, &event}; received data becomes a message posted as {4, 1, 0, 0,
// message}.
class CNetSink : public CNetSinkBase
{
public:
    // 0x1000c960
    explicit CNetSink(CGunEventQueue* queue);

    // 0x1000c980: a new sink for the same queue; null when memory runs out.
    CNetSinkBase* Clone() override;
    // 0x1000c9e0: event {1 when Result < 0, else 0; this; Result}. Returns the post's result.
    HRESULT __stdcall OnConnectResult(HRESULT result) override;
    // 0x1000ca30: event {3, this, 0}; Value is not used.
    HRESULT __stdcall Slot_0x08(unsigned long value) override;
    // 0x1000cb20: Data parsed into a message (GunParseMessage) and posted; the message is deleted
    // when the post fails. Returns the parse's or the post's result.
    HRESULT __stdcall OnReceive(const char* data, unsigned long length) override;
    // 0x1000ca80: event {2, this, Reason}.
    HRESULT __stdcall OnDisconnected(HRESULT reason) override;
    // 0x1000cad0: event {4, this, Value}.
    HRESULT __stdcall Slot_0x14(unsigned long value) override;

private:
    CGunEventQueue* m_Queue;         // +0x10 the connection's event queue
};

// The connection's COM initialisation object (+0x38, 3 bytes): its first byte says that the
// library's allocator exists, the second that CoInitializeEx succeeded. The connection creates
// it in InitCom and deletes it in its destructor; the members are defined with the connection
// (GunConnection.cpp).
struct GunComInit
{
    // 0x10008070: both flags clear.
    GunComInit();
    // 0x10008080: CoUninitialize when CoInitializeEx succeeded.
    ~GunComInit();

    // 0x10008090 (__stdcall, the object as first argument): CoInitializeEx(0,
    // COINIT_MULTITHREADED) on the calling thread, then the library's allocator (E_OUTOFMEMORY
    // when it cannot be created).
    HRESULT Start();

    bool IsAllocatorReady() const { return m_AllocatorReady != 0; }

private:
    unsigned char m_AllocatorReady;   // +0x00
    unsigned char m_ComInitialized;   // +0x01
    unsigned char Field_0x02;         // +0x02 cleared by the constructor, never read
};

// .data 0x1005502c: the instance GUID of every connect; always GUID_NULL (any instance): nothing
// writes it (the hosting path only compares with it, 0x10031d4f, 0x10035bc1).
extern GUID g_GunInstanceGUID;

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
    // The transport's callbacks.
    class CCallbacks : public CGunNetCallbacks
    {
    public:
        explicit CCallbacks(CNetClientGlue* glue) : m_Glue(glue) {}
        unsigned long __stdcall OnReceive(const unsigned char* data, CGunDP8Client* client,
                                          GunRecordContext* recordContext, unsigned long length,
                                          unsigned long context, unsigned long time) override;
        void __stdcall OnConnectComplete(unsigned long asyncHandle, unsigned long result, CGunRecordReader* replyData,
                                         unsigned long context) override;
        void __stdcall OnEnumHostsResponse(GunHostPort host, void* userContext, CGunRecordReader* responseData,
                                           const wchar_t* sessionName, GUID instance, GUID application,
                                           unsigned long roundTrip, unsigned long context) override;
        void __stdcall OnBeforeSend(CGunEndpoint* endpoint, DWORD** handleOut, unsigned char** data,
                                    unsigned long* size, unsigned long capacity, CGunDP8Client* client) override;
        bool __stdcall OnReceiveFilter(unsigned char** data, unsigned long* size, unsigned long context) override;
        void __stdcall Slot_0x14(unsigned long arg1, unsigned long arg2, unsigned long arg3,
                                 unsigned long arg4) override;
        void __stdcall OnSendComplete(unsigned long result, unsigned long asyncHandle, unsigned long sendTime,
                                      unsigned long headerWord, unsigned long context) override;
        void __stdcall OnTerminateSession(unsigned long reason, CGunRecordReader* terminateData,
                                          unsigned long context) override;
        void __stdcall OnClockRecord(unsigned long state, const unsigned char* record, CGunRecordReader* data) override;
        void __stdcall OnLatency(unsigned long value) override;

    private:
        CNetClientGlue* m_Glue; // the glue that holds this face
    };

    // The transport queue's handler (vtable 0x10049540).
    class CQueueHandler : public CGunQueueHandler
    {
    public:
        explicit CQueueHandler(CNetClientGlue* glue) : m_Glue(glue) {}
        // 0x10008d90: items of kind 50000 / 50001 to the client's HandleEvent (context 0). S_OK.
        HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage* item) override;

    private:
        CNetClientGlue* m_Glue; // the glue that holds this face
    };

    // The receiver of records in reply data (vtable 0x1004953c).
    class CReplySink : public CGunRecordSink
    {
    public:
        explicit CReplySink(CNetClientGlue* glue) : m_Glue(glue) {}
        // 0x10008d50: the record to the sink's OnReceive with the 16-bit length; the length is
        // returned.
        unsigned long __stdcall OnRecord(const unsigned char* record, CGunDP8Client* client,
                                         GunRecordContext* context, unsigned long length,
                                         unsigned long time) override;

    private:
        CNetClientGlue* m_Glue; // the glue that holds this face
    };

    // The faces point back at this glue; every other member is set by Create.
    CNetClientGlue() : m_Callbacks(this), m_QueueHandler(this), m_ReplySink(this) {}

    // 0x100080d0: a glue, a transport queue and a DirectPlay client connecting to Host:Port for
    // Application, with Sink attached (Sink->Field_0x04 the glue, Sink->Endpoint the server's
    // endpoint, Sink->Field_0x0c the client). The endpoint sends guaranteed and flushes when
    // full. S_OK, or 0xC1120401 for any failure (also without the allocator).
    static HRESULT __stdcall Create(const GunComInit* comInit, const char* host, unsigned long port, GUID application,
                                    CNetSinkBase* sink);

    // Slot +0x00, 0x10008340.
    virtual HRESULT Close(bool fromTransport);
    // Slot +0x04, 0x100083f0: pops the transport queue until it is empty. 0xC1120008 without a
    // queue, else S_OK.
    virtual HRESULT Pump();

private:
    CNetSinkBase* m_Sink;
    CGunQueue* m_Queue;              // the transport queue
    bool m_Pumping;
    bool m_CloseRequested;
    bool m_Closed;
    CCallbacks m_Callbacks;
    CQueueHandler m_QueueHandler;
    CReplySink m_ReplySink;
    CGunDP8Client* m_Client;
    DWORD m_ConnectHandle;           // an async connect handle; 0 (the client connects synchronously)
};
