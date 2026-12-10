// The network sink between a connection and its transport: the connection sends through it, and
// the transport reports to it (connect result, received data, disconnect), which turns each
// report into an item of the connection's event queue. The client glue joins the sink to one
// DirectPlay client and its transport queue, which the connection pumps.
//
// The connection keeps the sink of its current DirectPlay connection and deletes it through
// this base class, whose destructor is not virtual, as in the original. The six callbacks are
// pure in the base.
//
// Retail: gundll.dll, the client glue, the sink base and the derived sink.

#pragma once

#include "GunDP8Client.h"
#include "GunEventQueue.h"
#include "GunNetShared.h"

#include <windows.h>

#include <cstddef>

class CGunEndpoint;
class CGunEventQueue;
class CNetSinkBase;

// The kind of a transport event as the derived sink posts it (copied by the queue): the
// connection is up, it could not be made (a connect result below zero), or it ended.
enum GunTransportEventType : unsigned long
{
    GUN_TRANSPORT_CONNECTED = 0,
    GUN_TRANSPORT_CONNECT_FAILED = 1,
    GUN_TRANSPORT_DISCONNECTED = 2,
    // Port-only: posted by the connection's Disconnect for the sink it closed, behind every event
    // of that sink; the sink is deleted when it is handled.
    GUN_TRANSPORT_SINK_RELEASED = 5,
};

struct GunTransportEvent
{
    unsigned long Kind;     // GunTransportEventType
    CNetSinkBase* Sink;     // the sink that reported it
    HRESULT Result;         // connect result, or the reason of the end
};

// The transport event {kind, sink, result} posted to queue as a GUN_QUEUE_ITEM_TRANSPORT_EVENT,
// copied by the queue (the derived sink's reports and the connection's port-only
// GUN_TRANSPORT_SINK_RELEASED). Returns the post's result.
HRESULT GunPostTransportEvent(CGunEventQueue* queue, unsigned long kind, CNetSinkBase* sink, HRESULT result);

class CNetSinkBase
{
public:
    // Every field zero.
    CNetSinkBase();
    // Frees Field_0x04 (operator delete, no destructor).
    ~CNetSinkBase();

    // A new sink for the same queue.
    virtual CNetSinkBase* Clone() = 0;
    // The connect result.
    virtual HRESULT __stdcall OnConnectResult(HRESULT result) = 0;
    virtual HRESULT __stdcall Slot_0x08(unsigned long value) = 0;
    // Received bytes, a 16-bit length.
    virtual HRESULT __stdcall OnReceive(const char* data, unsigned long length) = 0;
    // The connection ended.
    virtual HRESULT __stdcall OnDisconnected(HRESULT reason) = 0;
    virtual HRESULT __stdcall Slot_0x14(unsigned long value) = 0;

    // m_Endpoint->Append, then m_Endpoint->Flush. GUN_E_NOTCONNECTED without an endpoint or when
    // the flush fails; the append's result when it fails.
    HRESULT __stdcall Send(const char* bytes, unsigned long length);
    // The glue's Close (from the caller); without a glue, the client's Close after
    // the three pointers are cleared; S_OK without either.
    HRESULT __stdcall Close();
    // The glue's Pump. GUN_E_NOTINITIALIZED without a glue, else S_OK.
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
    void* Field_0x04;              // the glue; freed by the destructor
    CGunEndpoint* m_Endpoint;        // null once the transport is closed
    void* Field_0x0c;              // the DirectPlay client (CGunDP8Transport) that Close closes
};

// The sink of a connection. Field_0x04 is the glue, Field_0x0c the DirectPlay client
// (CGunDP8Transport). Every report becomes a transport event posted to m_Queue; received data
// becomes a message posted as a GUN_QUEUE_ITEM_MESSAGE with GUN_QUEUE_FLAG_KEEP_BODY.
class CNetSink : public CNetSinkBase
{
public:
    explicit CNetSink(CGunEventQueue* queue);

    // A new sink for the same queue; null when memory runs out.
    CNetSinkBase* Clone() override;
    // Event GUN_TRANSPORT_CONNECT_FAILED when result < 0, else GUN_TRANSPORT_CONNECTED, with this
    // sink and result. Returns the post's result.
    HRESULT __stdcall OnConnectResult(HRESULT result) override;
    // Event 3 with this sink and S_OK; value is not used. The connection ignores event 3.
    HRESULT __stdcall Slot_0x08(unsigned long value) override;
    // Data parsed into a message (GunParseMessage) and posted; the message is deleted
    // when the post fails. Returns the parse's or the post's result.
    HRESULT __stdcall OnReceive(const char* data, unsigned long length) override;
    // Event GUN_TRANSPORT_DISCONNECTED with this sink and reason.
    HRESULT __stdcall OnDisconnected(HRESULT reason) override;
    // Event 4 with this sink and value as the result. The connection ignores event 4.
    HRESULT __stdcall Slot_0x14(unsigned long value) override;

private:
    CGunEventQueue* m_Queue;         // the connection's event queue
};

// The connection's COM initialisation object: its first byte says that the
// library's allocator exists, the second that CoInitializeEx succeeded. The connection creates
// it in InitCom and deletes it in its destructor; the members are defined with the connection
// (GunConnection.cpp).
struct GunComInit
{
    // Both flags clear.
    GunComInit();
    // CoUninitialize when CoInitializeEx succeeded.
    ~GunComInit();

    // CoInitializeEx(0, COINIT_MULTITHREADED) on the calling thread, then the library's allocator
    // (E_OUTOFMEMORY when it cannot be created).
    HRESULT Start();

    bool IsAllocatorReady() const { return m_AllocatorReady != 0; }

private:
    unsigned char m_AllocatorReady;
    unsigned char m_ComInitialized;
    unsigned char Field_0x02;         // cleared by the constructor, never read
};

// The instance GUID of every connect; always GUID_NULL (any instance): nothing writes it (the
// hosting path only compares with it).
extern GUID g_GunInstanceGUID;

// The glue between a sink and its DirectPlay client, with three interfaces for the transport.
// It exists from Connect until its own Close or Pump deletes it.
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

    // The transport queue's handler.
    class CQueueHandler : public CGunQueueHandler
    {
    public:
        explicit CQueueHandler(CNetClientGlue* glue) : m_Glue(glue) {}
        // Items of kind GUN_TRANSPORT_RECEIVE / GUN_TRANSPORT_MESSAGE to the client's HandleEvent
        // (context 0). S_OK.
        HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage* item) override;

    private:
        CNetClientGlue* m_Glue; // the glue that holds this face
    };

    // The receiver of records in reply data.
    class CReplySink : public CGunRecordSink
    {
    public:
        explicit CReplySink(CNetClientGlue* glue) : m_Glue(glue) {}
        // The record to the sink's OnReceive with the 16-bit length; the length is
        // returned.
        unsigned long __stdcall OnRecord(const unsigned char* record, CGunDP8Client* client,
                                         GunRecordContext* context, unsigned long length,
                                         unsigned long time) override;

    private:
        CNetClientGlue* m_Glue; // the glue that holds this face
    };

    // The faces point back at this glue; every other member is set by Create.
    CNetClientGlue() : m_Callbacks(this), m_QueueHandler(this), m_ReplySink(this) {}

    // A glue, a transport queue and a DirectPlay client connecting to host:port for
    // application, with sink attached (its Field_0x04 the glue, its m_Endpoint the server's
    // endpoint, its Field_0x0c the client). The endpoint sends guaranteed and flushes when
    // full. S_OK, or GUN_E_CONNECTFAILED for any failure (also without the allocator).
    static HRESULT __stdcall Create(const GunComInit* comInit, const char* host, unsigned long port, GUID application,
                                    CNetSinkBase* sink);

    virtual HRESULT Close(bool fromTransport);
    // Pops the transport queue until it is empty. GUN_E_NOTINITIALIZED without a queue, else
    // S_OK.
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
