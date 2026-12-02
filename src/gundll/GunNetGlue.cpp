// The network sink (its base: construction, destruction, the send of one message, close and
// pump; the derived sink's reports to the connection's queue) and the client glue between a sink
// and its m_DirectPlay client.
//
// Retail: gundll.dll, client glue (0x100080d0..0x1000846f, 0x10008c00..0x10008dbf), sink base
// (0x10008900..0x100089df), derived sink (0x1000c960..0x1000cb9f).

#include "GunNetGlue.h"

#include "GunMemory.h"
#include "GunMessageFactory.h"
#include "GunMessages.h"
#include "GunNetAllocator.h"
#include "GunNetEndpoint.h"
#include "GunDll/Protocol.h"

#include <new>

GUID g_GunInstanceGUID = {};

namespace
{
    // A transport event posted to the connection's queue (0x1000c9e0..0x1000cb1a): {0, 0, 0,
    // 0x0c, &event}, copied by the queue.
    HRESULT PostTransportEvent(CGunEventQueue* queue, unsigned long kind, CNetSinkBase* sink, HRESULT result)
    {
        GunTransportEvent event;
        event.kind = kind;
        event.sink = sink;
        event.result = result;
        Gun2::GUNQueueMessage item;
        item.Field_0x00 = 0;
        item.kind = 0;
        item.Field_0x08 = 0;
        item.size = sizeof(GunTransportEvent);
        item.body = reinterpret_cast<Gun2::GUNMessage*>(&event);
        return queue->Post(&item);
    }
}

// 0x10008900
CNetSinkBase::CNetSinkBase()
{
    Field_0x04 = nullptr;
    m_Endpoint = nullptr;
    Field_0x0c = nullptr;
}

// 0x10008920
CNetSinkBase::~CNetSinkBase()
{
    GunFree(Field_0x04);
}

// 0x10008940. The append's out argument is this function's own Sink argument slot (0x1000895d).
HRESULT __stdcall CNetSinkBase::Send(const char* bytes, unsigned long length)
{
    if (m_Endpoint == nullptr)
        return GUN_E_NOTCONNECTED;
    void* out = this;
    HRESULT result = m_Endpoint->Append(&out, bytes, length);
    if (result >= 0)
    {
        result = m_Endpoint->Flush();
        if (result < 0)
            result = GUN_E_NOTCONNECTED;
    }
    return result;
}

// 0x10008980
HRESULT __stdcall CNetSinkBase::Close()
{
    if (Field_0x04 != nullptr)
        return static_cast<CNetClientGlue*>(Field_0x04)->Close(false);
    HRESULT result = S_OK;
    CGunDP8Transport* const client = static_cast<CGunDP8Transport*>(Field_0x0c);
    if (client == nullptr)
        return result;

    Field_0x04 = nullptr;
    m_Endpoint = nullptr;
    Field_0x0c = nullptr;
    result = client->Close(0);
    return result;
}

// 0x100089c0
HRESULT __stdcall CNetSinkBase::Pump()
{
    if (Field_0x04 == nullptr)
        return GUN_E_NOTINITIALIZED;
    static_cast<CNetClientGlue*>(Field_0x04)->Pump();
    return S_OK;
}

// 0x1000c960
CNetSink::CNetSink(CGunEventQueue* newQueue)
{
    m_Queue = newQueue;
}

// 0x1000c980
CNetSinkBase* CNetSink::Clone()
{
    return new (std::nothrow) CNetSink(m_Queue);
}

// 0x1000c9e0
HRESULT __stdcall CNetSink::OnConnectResult(HRESULT result)
{
    return PostTransportEvent(m_Queue, result < 0 ? GUN_TRANSPORT_CONNECT_FAILED : GUN_TRANSPORT_CONNECTED, this, result);
}

// 0x1000ca30
HRESULT __stdcall CNetSink::Slot_0x08(unsigned long value)
{
    (void)value;
    return PostTransportEvent(m_Queue, 3, this, S_OK);
}

// 0x1000cb20
HRESULT __stdcall CNetSink::OnReceive(const char* data, unsigned long length)
{
    CGunMessage* message = nullptr;
    HRESULT result = GunParseMessage(data, length, &message);
    if (result >= 0)
    {
        Gun2::GUNQueueMessage item;
        item.Field_0x00 = GUN_QUEUE_FLAG_KEEP_BODY;
        item.kind = 1;
        item.Field_0x08 = 0;
        item.size = 0;
        item.body = reinterpret_cast<Gun2::GUNMessage*>(message);
        result = m_Queue->Post(&item);
        if (result >= 0)
            return result;
    }
    if (message != nullptr)
        delete message;
    return result;
}

// 0x1000ca80
HRESULT __stdcall CNetSink::OnDisconnected(HRESULT reason)
{
    return PostTransportEvent(m_Queue, GUN_TRANSPORT_DISCONNECTED, this, reason);
}

// 0x1000cad0
HRESULT __stdcall CNetSink::Slot_0x14(unsigned long value)
{
    return PostTransportEvent(m_Queue, 4, this, (HRESULT)value);
}

// 0x100080d0. The client's Connect gets the host, {0, Port}, the application and the instance
// GUID (.data 0x1005502c), no async request and no handle. On a failure the glue block is freed
// (no destructor), the client closed and deleted, the queue released.
HRESULT __stdcall CNetClientGlue::Create(const GunComInit* comInit, const char* host, unsigned long port,
                                         GUID application, CNetSinkBase* sink)
{
    GUID instance = g_GunInstanceGUID;
    CGunDP8Client* client = nullptr;
    CGunQueue* queue = nullptr;
    if (!comInit->allocatorReady)
        return GUN_E_CONNECTFAILED;
    HRESULT result;
    CNetClientGlue* const glue = new (std::nothrow) CNetClientGlue;
    if (glue == nullptr)
    {
        result = E_OUTOFMEMORY;
    }
    else
    {
        glue->m_Sink = nullptr;
        glue->m_Queue = nullptr;
        glue->m_Pumping = false;
        glue->m_CloseRequested = false;
        glue->m_Closed = false;
        glue->m_Client = nullptr;
        glue->m_ConnectHandle = 0;
        result = CGunQueue::Create(&queue, g_GunAllocator);
        if (result >= 0)
            result = CGunDP8Client::Create(&client, g_GunAllocator, &glue->m_Callbacks, queue);
        if (result >= 0)
        {
            GunHostPort hostPort;
            hostPort.address[0] = 0;
            hostPort.address[1] = 0;
            hostPort.address[2] = 0;
            hostPort.address[3] = 0;
            hostPort.port = (unsigned short)port;
            hostPort.pad = 0;
            result = client->Connect(host, hostPort, &application, &instance, nullptr, nullptr);
        }
        if (result >= 0)
        {
            client->SetGlue(glue);
            glue->m_Client = client;
            glue->m_Sink = sink;
            sink->Field_0x04 = glue;
            CGunEndpoint* const endpoint = client->GetServerEndpoint();
            if (glue->m_Sink != nullptr)
            {
                glue->m_Sink->m_Endpoint = endpoint;
                glue->m_Sink->Field_0x0c = static_cast<CGunDP8Transport*>(client);
            }
            if (endpoint != nullptr)
            {
                endpoint->SetField_0x0c(0);
                endpoint->SetAutoFlush(1);
            }
            glue->m_Queue = queue;
            return S_OK;
        }
        GunFree(glue);
    }
    if (client != nullptr)
    {
        client->Close(0);
        client->Destroy();
        client = nullptr;
    }
    if (queue != nullptr)
        queue->Release();
    if (result >= 0)
        return result;
    return GUN_E_CONNECTFAILED;
}

// 0x10008340. From the caller (bFromTransport false) the connect is cancelled when a handle is
// held and the client closed (m_DirectPlay's Close(0); a TERMINATE_SESSION is posted to the
// transport queue). Inside Pump only the request is noted. Otherwise the glue drains the
// transport queue (the posted TERMINATE_SESSION reports the end to the sink; kept RECEIVE buffers
// are returned to the closed m_DirectPlay object), releases it, deletes the client and frees
// itself (no destructor). Returns the client's Close result.
HRESULT CNetClientGlue::Close(bool fromTransport)
{
    HRESULT result = S_OK;
    if (m_Closed)
        return result;
    if (!fromTransport && m_Client != nullptr)
    {
        if (m_ConnectHandle != 0)
        {
            m_Client->CancelConnect(m_ConnectHandle);
            m_ConnectHandle = 0;
        }
        result = m_Client->Close(0);
    }
    if (m_Pumping)
    {
        m_CloseRequested = true;
        return result;
    }
    m_Closed = true;
    if (m_Queue != nullptr)
    {
        while (m_Queue->Pop(&m_QueueHandler) >= 0)
        {
        }
        m_Queue->Release();
        m_Queue = nullptr;
    }
    if (m_Client != nullptr)
    {
        m_Client->Destroy();
        m_Client = nullptr;
    }
    GunFree(this);
    return result;
}

// 0x100083f0. A Close requested meanwhile is carried out after the queue ran empty.
HRESULT CNetClientGlue::Pump()
{
    if (m_Queue == nullptr)
        return GUN_E_NOTINITIALIZED;
    m_Pumping = true;
    while (m_Queue->Pop(&m_QueueHandler) >= 0)
    {
    }
    m_Pumping = false;
    if (!m_CloseRequested)
        return S_OK;

    m_Closed = true;
    if (m_Queue != nullptr)
    {
        while (m_Queue->Pop(&m_QueueHandler) >= 0)
        {
        }
        m_Queue->Release();
        m_Queue = nullptr;
    }
    if (m_Client != nullptr)
    {
        m_Client->Destroy();
        m_Client = nullptr;
    }
    GunFree(this);
    return S_OK;
}

CNetClientGlue* CNetClientGlue::CCallbacks::Glue()
{
    return reinterpret_cast<CNetClientGlue*>(reinterpret_cast<char*>(this) - offsetof(CNetClientGlue, m_Callbacks));
}

CNetClientGlue* CNetClientGlue::CQueueHandler::Glue()
{
    return reinterpret_cast<CNetClientGlue*>(reinterpret_cast<char*>(this) - offsetof(CNetClientGlue, m_QueueHandler));
}

CNetClientGlue* CNetClientGlue::CReplySink::Glue()
{
    return reinterpret_cast<CNetClientGlue*>(reinterpret_cast<char*>(this) - offsetof(CNetClientGlue, m_ReplySink));
}

// 0x10008d10. Only the low 16 bits of the result count for the caller.
unsigned long __stdcall CNetClientGlue::CCallbacks::OnReceive(const unsigned char* data, CGunDP8Client* client,
                                                              GunRecordContext* recordContext, unsigned long length,
                                                              unsigned long context, unsigned long time)
{
    (void)client;
    (void)recordContext;
    (void)context;
    (void)time;
    const unsigned short count = (unsigned short)length;
    CNetSinkBase* const sink = Glue()->m_Sink;
    if (sink != nullptr)
        sink->OnReceive(reinterpret_cast<const char*>(data), count);
    return count;
}

// 0x10008c00. The connect handle is cleared and the reply data's records are dispatched first.
// Unless the glue is closed, the sink gets S_OK, 0xC1120401 (failed) or E_ACCESSDENIED (refused);
// on a failure the sink's pointers are cleared before and the glue closes itself after.
void __stdcall CNetClientGlue::CCallbacks::OnConnectComplete(unsigned long asyncHandle, unsigned long result,
                                                             CGunRecordReader* replyData, unsigned long context)
{
    (void)asyncHandle;
    (void)context;
    CNetClientGlue* const self = Glue();
    self->m_ConnectHandle = 0;
    if (replyData != nullptr)
        replyData->Dispatch(&self->m_ReplySink, 0);
    if (self->m_Closed)
        return;
    HRESULT error = S_OK;
    if (result == 1)
        error = GUN_E_CONNECTFAILED;
    else if (result == 2)
        error = E_ACCESSDENIED;
    CNetSinkBase* const sink = self->m_Sink;
    if (sink != nullptr)
    {
        if (result != 0)
        {
            sink->Field_0x04 = nullptr;
            sink->m_Endpoint = nullptr;
            sink->Field_0x0c = nullptr;
        }
        sink->OnConnectResult(error);
    }
    if (result != 0)
        self->Close(true);
}

// 0x100082c0
void __stdcall CNetClientGlue::CCallbacks::OnEnumHostsResponse(GunHostPort host, void* userContext,
                                                               CGunRecordReader* responseData, const wchar_t* sessionName,
                                                               GUID instance, GUID application, unsigned long roundTrip,
                                                               unsigned long context)
{
    (void)host;
    (void)userContext;
    (void)responseData;
    (void)sessionName;
    (void)instance;
    (void)application;
    (void)roundTrip;
    (void)context;
}

// 0x100082d0
void __stdcall CNetClientGlue::CCallbacks::OnBeforeSend(CGunEndpoint* endpoint, DWORD** handleOut, unsigned char** data,
                                                        unsigned long* size, unsigned long capacity, CGunDP8Client* client)
{
    (void)endpoint;
    (void)handleOut;
    (void)data;
    (void)size;
    (void)capacity;
    (void)client;
}

// 0x100082e0
bool __stdcall CNetClientGlue::CCallbacks::OnReceiveFilter(unsigned char** data, unsigned long* size,
                                                           unsigned long context)
{
    (void)data;
    (void)size;
    (void)context;
    return true;
}

// 0x100082f0
void __stdcall CNetClientGlue::CCallbacks::Slot_0x14(unsigned long arg1, unsigned long arg2, unsigned long arg3,
                                                     unsigned long arg4)
{
    (void)arg1;
    (void)arg2;
    (void)arg3;
    (void)arg4;
}

// 0x10008300
void __stdcall CNetClientGlue::CCallbacks::OnSendComplete(unsigned long result, unsigned long asyncHandle,
                                                          unsigned long sendTime, unsigned long headerWord,
                                                          unsigned long context)
{
    (void)result;
    (void)asyncHandle;
    (void)sendTime;
    (void)headerWord;
    (void)context;
}

// 0x10008c90. The terminate data is not looked at. The sink's pointers are cleared, the sink gets
// the reason (0 host terminated 0xC112040E, 1 connection lost 0xC112040C, 2 closed by the library
// 0xC112040D, 3 other 0xC112040F) and is forgotten; then the glue closes itself.
void __stdcall CNetClientGlue::CCallbacks::OnTerminateSession(unsigned long reason, CGunRecordReader* terminateData,
                                                              unsigned long context)
{
    (void)terminateData;
    (void)context;
    HRESULT error = S_OK;
    switch (reason)
    {
    case 0:
        error = GUN_E_DROPPED_0E;
        break;
    case 1:
        error = GUN_E_DROPPED_0C;
        break;
    case 2:
        error = GUN_E_DROPPED_0D;
        break;
    case 3:
        error = GUN_E_DROPPED_0F;
        break;
    default:
        break;
    }
    CNetClientGlue* const self = Glue();
    CNetSinkBase* const sink = self->m_Sink;
    if (sink != nullptr)
    {
        sink->Field_0x04 = nullptr;
        sink->m_Endpoint = nullptr;
        sink->Field_0x0c = nullptr;
        sink->OnDisconnected(error);
        self->m_Sink = nullptr;
    }
    self->Close(true);
}

// 0x10008320
void __stdcall CNetClientGlue::CCallbacks::OnClockRecord(unsigned long state, const unsigned char* record,
                                                         CGunRecordReader* data)
{
    (void)state;
    (void)record;
    (void)data;
}

// 0x10008330
void __stdcall CNetClientGlue::CCallbacks::OnLatency(unsigned long value)
{
    (void)value;
}

// 0x10008d90
HRESULT __stdcall CNetClientGlue::CQueueHandler::OnQueueItem(Gun2::GUNQueueMessage* item)
{
    if (item->kind == GUN_TRANSPORT_RECEIVE || item->kind == GUN_TRANSPORT_MESSAGE)
    {
        CGunDP8Client* const client = Glue()->m_Client;
        if (client != nullptr)
            client->HandleEvent(item, 0);
    }
    return S_OK;
}

// 0x10008d50
unsigned long __stdcall CNetClientGlue::CReplySink::OnRecord(const unsigned char* record, CGunDP8Client* client,
                                                             GunRecordContext* context, unsigned long length,
                                                             unsigned long time)
{
    (void)client;
    (void)context;
    (void)time;
    const unsigned short count = (unsigned short)length;
    CNetSinkBase* const sink = Glue()->m_Sink;
    if (sink != nullptr)
        sink->OnReceive(reinterpret_cast<const char*>(record), count);
    return count;
}
