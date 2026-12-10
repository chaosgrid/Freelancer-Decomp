// The DirectPlay 8 client transport: one IDirectPlay8Client, its message handler that runs on
// DirectPlay's threads, and the processing of the handler's messages on the dispatching thread.
//
// Threads. DirectPlay calls MessageHandler on its own threads; the handler only
// copies the message (RECEIVE: the 0x18-byte structure, the buffer itself kept with
// DPNSUCCESS_PENDING; CONNECT_COMPLETE and TERMINATE_SESSION: the structure and its data in one
// allocator block) and posts it to the transport queue. SEND_COMPLETE frees the sent buffer there
// at once. Everything else happens when the queue is popped on the thread that pumps the glue
// (IGunConnection::DispatchQueue, or the glue's Close): HandleEvent parses the
// received records and returns the buffer with ReturnBuffer, reports connect results and the end
// of the session. No critical section of its own: the queue's spin lock guards the list, and
// inside it the shared link pool's lock is taken for a link.
//
// Retail: gundll.dll, class CDP8Client.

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

// The kinds of the transport queue's items: a RECEIVE, any other DirectPlay message.
constexpr unsigned long GUN_TRANSPORT_RECEIVE = 50000;
constexpr unsigned long GUN_TRANSPORT_MESSAGE = 50001;

// The send priority of an endpoint (CGunClientEndpoint::m_Priority) and of
// CGunDP8Transport::GetSendQueueInfo.
enum GunSendPriority : unsigned long
{
    GUN_PRIORITY_LOW = 0,
    GUN_PRIORITY_NORMAL = 1,
    GUN_PRIORITY_HIGH = 2,
};

// The result CGunNetCallbacks::OnConnectComplete gets.
enum GunConnectResult : unsigned long
{
    GUN_CONNECT_OK = 0,
    GUN_CONNECT_FAILED = 1,
    GUN_CONNECT_REJECTED = 2, // refused by the host
};

// The result CGunNetCallbacks::OnSendComplete gets.
enum GunSendResult : unsigned long
{
    GUN_SEND_OK = 0,
    GUN_SEND_TIMED_OUT = 1,
    GUN_SEND_FAILED = 2,
    GUN_SEND_CANCELLED = 3,
};

// The reason CGunNetCallbacks::OnTerminateSession gets.
enum GunTerminateReason : unsigned long
{
    GUN_TERMINATE_HOST = 0,            // the host ended the session
    GUN_TERMINATE_CONNECTION_LOST = 1,
    GUN_TERMINATE_CANCELLED = 2,       // closed by the library
    GUN_TERMINATE_OTHER = 3,
};

// GunConnectRequest::Kind.
enum GunRequestKind : unsigned long
{
    GUN_REQUEST_ENUMERATION = 0,
    GUN_REQUEST_CONNECT = 2,
};

// Host and port of a connect, passed by value: the IPv4 bytes used when no host name is given,
// then the port.
struct GunHostPort
{
    unsigned char Address[4];  // +0x00
    unsigned short Port;       // +0x04
    unsigned short Pad;
};

static_assert(sizeof(GunHostPort) == 8, "host and port");

// The transport's callbacks (the glue's interface), called on the dispatching thread except
// where noted. context is HandleEvent's context (0 from the glue).
class CGunNetCallbacks
{
public:
    // Application data; returns the bytes taken in its low 16 bits.
    virtual unsigned long __stdcall OnReceive(const unsigned char* data, CGunDP8Client* client,
                                              GunRecordContext* recordContext, unsigned long length,
                                              unsigned long context, unsigned long time) = 0;
    // result is a GunConnectResult.
    virtual void __stdcall OnConnectComplete(unsigned long asyncHandle, unsigned long result,
                                             CGunRecordReader* replyData, unsigned long context) = 0;
    // Nothing.
    virtual void __stdcall OnEnumHostsResponse(GunHostPort host, void* userContext, CGunRecordReader* responseData,
                                               const wchar_t* sessionName, GUID instance, GUID application,
                                               unsigned long roundTrip, unsigned long context) = 0;
    // Before a send, may replace the data; nothing.
    virtual void __stdcall OnBeforeSend(CGunEndpoint* endpoint, DWORD** handleOut, unsigned char** data,
                                        unsigned long* size, unsigned long capacity, CGunDP8Client* client) = 0;
    // Before the records of a RECEIVE, may replace the data; true.
    virtual bool __stdcall OnReceiveFilter(unsigned char** data, unsigned long* size, unsigned long context) = 0;
    // Nothing; never called by the client.
    virtual void __stdcall Slot_0x14(unsigned long arg1, unsigned long arg2, unsigned long arg3,
                                     unsigned long arg4) = 0;
    // A queued SEND_COMPLETE (result a GunSendResult); nothing.
    virtual void __stdcall OnSendComplete(unsigned long result, unsigned long asyncHandle, unsigned long sendTime,
                                          unsigned long headerWord, unsigned long context) = 0;
    // The session ended; reason is a GunTerminateReason.
    virtual void __stdcall OnTerminateSession(unsigned long reason, CGunRecordReader* terminateData,
                                              unsigned long context) = 0;
    // A clock record; nothing.
    virtual void __stdcall OnClockRecord(unsigned long state, const unsigned char* record,
                                         CGunRecordReader* data) = 0;
    // A latency measurement; nothing.
    virtual void __stdcall OnLatency(unsigned long value) = 0;
};

// The transport's main interface.
class CGunDP8Transport
{
public:
    // The send interface of the first endpoint, null without one.
    virtual CGunEndpoint* __stdcall GetServerEndpoint() = 0;
    virtual HRESULT __stdcall AddEndpoint(CGunEndpoint** endpoint) = 0;
    virtual void __stdcall RemoveEndpoint(CGunEndpoint* endpoint) = 0;
    virtual void* __stdcall GetGlue() = 0;
    // 2.
    virtual unsigned long __stdcall GetKind() = 0;
    virtual unsigned long __stdcall GetLocalPlayerID() = 0;
    virtual HRESULT __stdcall GetConnectionInfo(void* info) = 0;
    // E_FAIL.
    virtual HRESULT __stdcall NotSupported(void* argument) = 0;
    virtual HRESULT __stdcall Close(unsigned long unused) = 0;
    virtual HRESULT __stdcall GetSendQueueInfo(DWORD* messages, DWORD* bytes, unsigned long priority) = 0;
    virtual HRESULT __stdcall HandleEvent(Gun2::GUNQueueMessage* item, unsigned long context) = 0;
    virtual HRESULT __stdcall EnumHosts(void* arg1, void* arg2, void** asyncOut, void* arg4, void* arg5) = 0;
    virtual HRESULT __stdcall CancelEnum(DWORD handle) = 0;
    virtual HRESULT __stdcall Connect(const char* host, GunHostPort hostPort, const GUID* application,
                                      const GUID* instance, void** asyncOut, DWORD* handleOut) = 0;
    virtual void __stdcall Destroy() = 0;
    virtual HRESULT __stdcall CancelSend(DWORD handle) = 0;
    virtual HRESULT __stdcall CancelConnect(DWORD handle) = 0;
    virtual void __stdcall SetGlue(void* glue) = 0;
    virtual HRESULT __stdcall Init() = 0;
    // Both 0.0.
    virtual double __stdcall GetTimeA() = 0;
    virtual double __stdcall GetTimeB() = 0;
};

// The send interface of the client.
class CGunDP8Sender
{
public:
    virtual HRESULT __stdcall SendBuffer(CGunClientEndpoint* endpoint, const _BUFFERDESC* buffer, unsigned long capacity,
                                         unsigned long timeout, unsigned long flags, unsigned long headerWord) = 0;
};

// The client's interface of asynchronous operations.
class CGunDP8AsyncSink
{
public:
    virtual HRESULT __stdcall OnAsyncOp(void* argument, void* operation) = 0;
};

// A connect or enumeration request (a local of Connect).
struct GunConnectRequest
{
    GunRequestKind Kind;
    const void* UserData;          // Connect's user connect data: null
    unsigned short UserDataSize;
    const char* Host;
    GUID Application;
    GUID Instance;
    DWORD* HandleOut;              // receives the connect's async handle when not null
    GunHostPort HostPort;
};

class CGunDP8Client : public CGunDP8Transport, public CGunDP8Sender, public CGunDP8AsyncSink
{
public:
    // A new client and its DirectPlay object (Init). E_INVALIDARG when an argument is
    // null, E_OUTOFMEMORY, or Init's result (the client deleted then). *client is always written.
    static HRESULT __stdcall Create(CGunDP8Client** client, CGunAllocator* allocator, CGunNetCallbacks* callbacks,
                                    CGunQueue* queue);

    // AddRefs allocator and queue and adds the server's endpoint.
    CGunDP8Client(CGunAllocator* allocator, CGunNetCallbacks* callbacks, CGunQueue* queue);
    // Deletes the endpoints, closes DirectPlay (Close), releases DirectPlay, the
    // allocator and the queue, and calls timeEndPeriod(1).
    ~CGunDP8Client();

    // The addresses, the local port probe, the DirectPlay connect.
    HRESULT DoConnect(GunConnectRequest* request);
    // A latency probe answered: the round trip averaged in.
    void OnLatencyProbe(unsigned long value);
    // DPN_MSGID_CREATE_PLAYER's player id kept.
    void OnCreatePlayer(const void* message);
    // A clock record.
    void OnClockRecord(const GunClockRecord* record);
    CGunQueue* GetQueue();
    // Nothing (called with 3000 and -1).
    static void __stdcall NoOp(unsigned long value);

    // DirectPlay's message handler (PFNDPNMESSAGEHANDLER), on DirectPlay's threads.
    static HRESULT WINAPI MessageHandler(void* context, DWORD messageID, void* message);

    CGunEndpoint* __stdcall GetServerEndpoint() override;
    HRESULT __stdcall AddEndpoint(CGunEndpoint** endpoint) override;
    void __stdcall RemoveEndpoint(CGunEndpoint* endpoint) override;
    void* __stdcall GetGlue() override;
    unsigned long __stdcall GetKind() override;
    unsigned long __stdcall GetLocalPlayerID() override;
    HRESULT __stdcall GetConnectionInfo(void* info) override;
    HRESULT __stdcall NotSupported(void* argument) override;
    HRESULT __stdcall Close(unsigned long unused) override;
    HRESULT __stdcall GetSendQueueInfo(DWORD* messages, DWORD* bytes, unsigned long priority) override;
    HRESULT __stdcall HandleEvent(Gun2::GUNQueueMessage* item, unsigned long context) override;
    HRESULT __stdcall EnumHosts(void* arg1, void* arg2, void** asyncOut, void* arg4, void* arg5) override;
    HRESULT __stdcall CancelEnum(DWORD handle) override;
    HRESULT __stdcall Connect(const char* host, GunHostPort hostPort, const GUID* application, const GUID* instance,
                              void** asyncOut, DWORD* handleOut) override;
    void __stdcall Destroy() override;
    HRESULT __stdcall CancelSend(DWORD handle) override;
    HRESULT __stdcall CancelConnect(DWORD handle) override;
    void __stdcall SetGlue(void* glue) override;
    HRESULT __stdcall Init() override;
    double __stdcall GetTimeA() override;
    double __stdcall GetTimeB() override;
    HRESULT __stdcall SendBuffer(CGunClientEndpoint* endpoint, const _BUFFERDESC* buffer, unsigned long capacity,
                                 unsigned long timeout, unsigned long flags, unsigned long headerWord) override;
    HRESULT __stdcall OnAsyncOp(void* argument, void* operation) override;

private:
    IDirectPlay8Client* m_DirectPlay;
    CGunAllocator* m_Allocator;
    CGunNetCallbacks* m_Callbacks;           // the glue's interface
    CGunQueue* m_Queue;                      // the transport queue
    GunEndpointList m_Endpoints;            // the server's endpoint
    unsigned long m_RoundTrip;               // averaged round trip in ms
    unsigned long Field_0x2c;
    double m_ClockOffset;                    // changed by the second half of a measurement
    void* m_Glue;
    GunRecordContext m_RecordContext;       // {GUN_RECORD_CONTEXT_CLIENT, this}
    unsigned long m_LocalPlayerID;
    unsigned char m_ClockPending;           // between the two halves of a measurement
    double m_ClockStart;                     // the clock at the first half
};
