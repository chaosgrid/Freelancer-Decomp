// The m_DirectPlay 8 client transport: creation and teardown, the connect, the send of an
// endpoint's buffer, m_DirectPlay's message handler and the processing of its messages.
//
// Retail: gundll.dll, CDP8Client (0x1002f850..0x10031050).

// winsock2.h before windows.h (which would bring winsock.h).
#include <winsock2.h>

#include "GunNetClient.h"

#include "GunMemory.h"
#include "GunNetAllocator.h"
#include "GunNetEndpoint.h"
#include "GunNetQueue.h"
#include "SDK/DPlay8Min.h"
#include "GunDll/GunDll.h"

#include <mmsystem.h>

#include <cstring>
#include <new>
#include <wchar.h>

namespace
{
    // The m_DirectPlay identifiers as the original holds them in .rdata.
    const GUID GUN_CLSID_DIRECT_PLAY8_CLIENT =   // 0x1004ae6c
        {0x743f1dc6, 0x5aba, 0x429f, {0x8b, 0xdf, 0xc5, 0x4d, 0x03, 0x25, 0x3d, 0xc2}};
    const GUID GUN_IID_DIRECT_PLAY8_CLIENT =     // 0x1004ae3c
        {0x5102dacd, 0x241b, 0x11d3, {0xae, 0xa7, 0x00, 0x60, 0x97, 0xb0, 0x14, 0x11}};
    const GUID GUN_CLSID_DIRECT_PLAY8_ADDRESS =  // 0x1004ae9c
        {0x934a9523, 0xa3ca, 0x4bc5, {0xad, 0xa0, 0xd6, 0xd9, 0x5d, 0x97, 0x94, 0x21}};
    const GUID GUN_IID_DIRECT_PLAY8_ADDRESS =    // 0x1004ae8c
        {0x83783300, 0x4063, 0x4c8a, {0x9d, 0xb3, 0x82, 0x83, 0x0a, 0x7f, 0xeb, 0x31}};
    const GUID GUN_CLSID_TCP_IP_PROVIDER =       // 0x1004addc
        {0xebfe7ba0, 0x628d, 0x11d2, {0xae, 0x0f, 0x00, 0x60, 0x97, 0xb0, 0x14, 0x11}};

    // CoCreateInstance's context for every m_DirectPlay object: CLSCTX_ALL (0x17).
    constexpr DWORD GUN_CLASS_CONTEXT = 0x17;

    // Address component names (.data 0x10051548, 0x1005155c) and the dotted form 0x10051568.
    const wchar_t g_GunComponentHostName[] = L"hostname";
    const wchar_t g_GunComponentPort[] = L"port";
    const wchar_t g_GunDottedFormat[] = L"%d.%d.%d.%d";

    // m_DirectPlay results the transport tells apart (0x1002fd55, 0x1002ff20, 0x1002ff71).
    constexpr HRESULT GUN_DPN_HOST_REJECTED = (HRESULT)0x80158260;
    constexpr HRESULT GUN_DPN_CONNECTION_LOST = (HRESULT)0x80158270;
    constexpr HRESULT GUN_DPN_HOST_TERMINATED = (HRESULT)0x80158480;
    constexpr HRESULT GUN_DPN_SEND_RESULT1 = (HRESULT)0x80158630;
    constexpr HRESULT GUN_DPN_USER_CANCEL = (HRESULT)0x80158650;

    // The event-log entry of a failed CoCreateInstance (0x1002fa69): source "GunService"
    // (.data 0x1005153c), event id 0xC0000008.
    const char g_GunEventSource[] = "GunService";
    constexpr DWORD GUN_EVENT_CREATE_FAILED = 0xc0000008;

    // The size of a buffer's header in front of its data (0x1002fb2e, 0x10030e0b).
    constexpr unsigned long GUN_BUFFER_HEADER_SIZE = 0x0c;

    // The 16-bit offset of the record loops must move forward. Port: the original keeps going
    // when it does not (see the callers).
    bool IsProgress(unsigned long offset, unsigned long next)
    {
        return (unsigned short)next > (unsigned short)offset;
    }
}

// 0x10030fd0
HRESULT __stdcall CGunDP8Client::Create(CGunDP8Client** client, CGunAllocator* newAllocator,
                                        CGunNetCallbacks* newCallbacks, CGunQueue* newQueue)
{
    CGunDP8Client* newClient = nullptr;
    HRESULT result;
    if (newAllocator == nullptr || newCallbacks == nullptr || client == nullptr)
    {
        result = E_INVALIDARG;
    }
    else
    {
        newClient = new (std::nothrow) CGunDP8Client(newAllocator, newCallbacks, newQueue);
        if (newClient == nullptr)
        {
            result = E_OUTOFMEMORY;
        }
        else
        {
            result = newClient->Init();
            if (result < 0)
            {
                delete newClient;
                newClient = nullptr;
            }
        }
    }
    if (client != nullptr)
        *client = newClient;
    return result;
}

// 0x1002f850. The list's allocator byte is initialised from the low byte of the allocator
// argument (0x1002f8a2); the list's sentinel is a 12-byte block of operator new (not tested for
// null). +0x2c and the glue (+0x38) are not set.
CGunDP8Client::CGunDP8Client(CGunAllocator* newAllocator, CGunNetCallbacks* newCallbacks, CGunQueue* newQueue)
{
    m_Allocator = newAllocator;
    m_DirectPlay = nullptr;
    m_Callbacks = newCallbacks;
    m_Queue = newQueue;
    m_Endpoints.allocator = (unsigned char)reinterpret_cast<uintptr_t>(newAllocator);
    GunEndpointNode* const sentinel = static_cast<GunEndpointNode*>(GunAlloc(sizeof(GunEndpointNode)));
    sentinel->next = sentinel;
    sentinel->prev = sentinel;
    m_Endpoints.head = sentinel;
    m_Endpoints.size = 0;
    m_RoundTrip = 0;
    m_ClockOffset = 0.0;
    m_LocalPlayerID = 0;
    m_ClockPending = 0;
    m_ClockStart = 0.0;
    m_RecordContext.kind = 0;
    m_RecordContext.client = this;
    m_Allocator->AddRef();
    m_Queue->AddRef();
    AddEndpoint(nullptr);
}

// 0x1002f920. Close posts a TERMINATE_SESSION into the queue, which the queue frees when this
// releases its last reference.
CGunDP8Client::~CGunDP8Client()
{
    while (m_Endpoints.size > 0)
    {
        GunEndpointNode* const node = m_Endpoints.head->next;
        if (node->endpoint != nullptr)
            delete node->endpoint;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        GunFree(node);
        --m_Endpoints.size;
    }
    Close(0);
    if (m_DirectPlay != nullptr)
    {
        m_DirectPlay->Release();
        m_DirectPlay = nullptr;
    }
    if (m_Allocator != nullptr)
    {
        m_Allocator->Release();
        m_Allocator = nullptr;
    }
    if (m_Queue != nullptr)
    {
        m_Queue->Release();
        m_Queue = nullptr;
    }
    timeEndPeriod(1);
    for (GunEndpointNode* node = m_Endpoints.head->next; node != m_Endpoints.head;)
    {
        GunEndpointNode* const next = node->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        GunFree(node);
        --m_Endpoints.size;
        node = next;
    }
    GunFree(m_Endpoints.head);
    m_Endpoints.head = nullptr;
    m_Endpoints.size = 0;
}

// 0x1002fa40. The client is m_DirectPlay's context for every message.
HRESULT __stdcall CGunDP8Client::Init()
{
    HRESULT result = CoCreateInstance(GUN_CLSID_DIRECT_PLAY8_CLIENT, nullptr, GUN_CLASS_CONTEXT, GUN_IID_DIRECT_PLAY8_CLIENT,
                                      reinterpret_cast<void**>(&m_DirectPlay));
    if (result < 0)
        GunReportEventA(g_GunEventSource, GUN_EVENT_CREATE_FAILED, nullptr, nullptr);
    else
        result = m_DirectPlay->Initialize(this, &CGunDP8Client::MessageHandler, 0);
    if (result < 0 && m_DirectPlay != nullptr)
    {
        m_DirectPlay->Release();
        m_DirectPlay = nullptr;
    }
    return result;
}

// 0x1002fab0 (on the send interface). The glue's hook may replace the data; the size handed to
// m_DirectPlay is the descriptor's in 16 bits. The buffer's header receives HeaderWord and the
// endpoint's completion flag and is m_DirectPlay's context for the send. A failed send frees the
// buffer. The async handle goes to the pointer the hook set (none does); before the send its
// variable holds the endpoint (the argument's slot, 0x1002fb4a).
HRESULT __stdcall CGunDP8Client::SendBuffer(CGunClientEndpoint* endpoint, const DPN_BUFFER_DESC* buffer,
                                            unsigned long capacity, unsigned long timeout, unsigned long flags,
                                            unsigned long headerWord)
{
    unsigned char* data = buffer->pBufferData;
    unsigned long size = (unsigned short)buffer->dwBufferSize;
    DWORD* handleOut = nullptr;
    CGunEndpoint* const interfaceObject = endpoint != nullptr ? static_cast<CGunEndpoint*>(endpoint) : nullptr;
    m_Callbacks->OnBeforeSend(interfaceObject, &handleOut, &data, &size, capacity, this);
    DPN_BUFFER_DESC send;
    send.dwBufferSize = (unsigned short)size;
    send.pBufferData = data;
    if (data != buffer->pBufferData)
        m_Allocator->Free(buffer->pBufferData);
    unsigned char* const header = data - GUN_BUFFER_HEADER_SIZE;
    reinterpret_cast<unsigned long*>(header)[1] = headerWord;
    header[8] = static_cast<CGunEndpoint*>(endpoint)->GetCompletionFlag();
    DPNHANDLE handle = (DPNHANDLE)reinterpret_cast<uintptr_t>(endpoint);
    HRESULT result = m_DirectPlay->Send(&send, 1, timeout, header, &handle, flags);
    if (result == DPNSUCCESS_PENDING)
        result = S_OK;
    else if (result < 0)
        endpoint->FreeBuffer();
    if (handleOut != nullptr)
        *handleOut = handle;
    return result;
}

// 0x1002fba0 (on the async interface): runs a queued request and frees it. Async requests are
// made only by the async forms of Connect and EnumHosts, which no path of the library uses.
HRESULT __stdcall CGunDP8Client::OnAsyncOp(void* argument, void* operation)
{
    (void)argument;
    GunConnectRequest* const request = static_cast<GunConnectRequest*>(operation);
    HRESULT result = E_FAIL;
    if (request->kind == 0)
        result = E_NOTIMPL;   // R1: the enumeration 0x10030460 is not rebuilt.
    else if (request->kind == 2)
        result = DoConnect(request);
    GunFree(request);
    return result;
}

// 0x1002fc00: one item of the transport queue, on the dispatching thread.
//
// A RECEIVE: the glue's filter may replace the data; the records are handled one after the other
// at a 16-bit offset until it reaches the 16-bit size: transport records here, application data
// (the rest of the buffer) to the glue. The m_DirectPlay buffer is returned with ReturnBuffer at
// the end (at once when the filter replaced the data, whose copy is freed at the end).
//
// Another message: CONNECT_COMPLETE (result 0 connected, 2 refused by the host, 1 any other
// failure; the transport records at the start of the reply data handled, the rest handed to the
// glue in a record reader), ENUM_HOSTS_RESPONSE, SEND_COMPLETE (the buffer freed) and
// TERMINATE_SESSION (reason 0 host terminated, 1 connection lost, 2 closed by the library,
// 3 other) go to the glue. A message body the queue kept (flags exactly 4) is freed at the end.
HRESULT __stdcall CGunDP8Client::HandleEvent(Gun2::GUNQueueMessage* item, unsigned long context)
{
    HRESULT result = S_OK;
    if (item->kind == GUN_TRANSPORT_RECEIVE)
    {
        const DPNMSG_RECEIVE* const receive = reinterpret_cast<const DPNMSG_RECEIVE*>(item->body);
        unsigned char* data = receive->pReceiveData;
        unsigned long size = (unsigned short)receive->dwReceiveDataSize;
        const bool keep = m_Callbacks->OnReceiveFilter(&data, &size, context);
        if (data != receive->pReceiveData)
            m_DirectPlay->ReturnBuffer(receive->hBufferHandle, 0);
        if (keep)
        {
            unsigned long offset = 0;
            if ((unsigned short)size > 0)
            {
                do
                {
                    const unsigned char* const record = data + (unsigned short)offset;
                    unsigned long taken;
                    if (*reinterpret_cast<const unsigned short*>(record) <= 999)
                        taken = GunHandleTransportRecord(record, this, &m_RecordContext, receive->dpnidSender);
                    else
                        taken = m_Callbacks->OnReceive(record, this, &m_RecordContext, size - offset, context,
                                                     receive->dpnidSender);
                    // The original (0x1002fcde) keeps going when the 16-bit offset does not move
                    // forward: a transport record of a type from 2 to 999 takes 0 bytes, and a
                    // clock record whose two lengths add up to 0xfff8 takes 0x10000; the loop then
                    // never ends. A record that wraps the offset back makes it handle the buffer
                    // again. The port ends the loop there and drops the rest of the buffer.
                    if (!IsProgress(offset, offset + taken))
                        break;
                    offset += taken;
                } while ((unsigned short)offset < (unsigned short)size);
            }
        }
        if (data != receive->pReceiveData)
            m_Allocator->Free(data);
        else
            m_DirectPlay->ReturnBuffer(receive->hBufferHandle, 0);
    }
    else if (item->kind == GUN_TRANSPORT_MESSAGE)
    {
        switch (item->Field_0x08)
        {
        case DPN_MSGID_CONNECT_COMPLETE:
        {
            DPNMSG_CONNECT_COMPLETE* const complete = reinterpret_cast<DPNMSG_CONNECT_COMPLETE*>(item->body);
            unsigned long outcome = 0;
            if (complete->hResultCode != S_OK)
                outcome = complete->hResultCode == GUN_DPN_HOST_REJECTED ? 2 : 1;
            GunStripTransportRecords(reinterpret_cast<const unsigned char**>(const_cast<const void**>(&complete->pvApplicationReplyData)),
                                     &complete->dwApplicationReplyDataSize, this, &m_RecordContext, complete->dwSize);
            CGunRecordReader* reader = nullptr;
            if (complete->dwApplicationReplyDataSize > 0)
                reader = new (std::nothrow) CGunRecordReader(static_cast<const unsigned char*>(complete->pvApplicationReplyData),
                                                             complete->dwApplicationReplyDataSize, &m_RecordContext, this);
            m_Callbacks->OnConnectComplete(complete->hAsyncOp, outcome, reader, context);
            if (reader != nullptr)
                delete reader;
            break;
        }
        case DPN_MSGID_ENUM_HOSTS_RESPONSE:
        {
            DPNMSG_ENUM_HOSTS_RESPONSE* const response = reinterpret_cast<DPNMSG_ENUM_HOSTS_RESPONSE*>(item->body);
            GunHostPort host;
            result = GunAddressToHostPort(response->pAddressSender, host.address);
            CGunRecordReader* reader = nullptr;
            if (response->dwResponseDataSize > 0)
                reader = new (std::nothrow) CGunRecordReader(static_cast<const unsigned char*>(response->pvResponseData),
                                                             response->dwResponseDataSize, &m_RecordContext, this);
            const DPN_APPLICATION_DESC* const desc = response->pApplicationDescription;
            m_Callbacks->OnEnumHostsResponse(host, response->pvUserContext, reader, desc->pwszSessionName,
                                           desc->guidInstance, desc->guidApplication, response->dwRoundTripLatencyMS,
                                           context);
            if (reader != nullptr)
                delete reader;
            response->pAddressSender->Release();
            break;
        }
        case DPN_MSGID_SEND_COMPLETE:
        {
            const DPNMSG_SEND_COMPLETE* const complete = reinterpret_cast<const DPNMSG_SEND_COMPLETE*>(item->body);
            unsigned long outcome;
            if (complete->hResultCode == S_OK)
                outcome = 0;
            else if (complete->hResultCode == GUN_DPN_SEND_RESULT1)
                outcome = 1;
            else
                outcome = complete->hResultCode == GUN_DPN_USER_CANCEL ? 3 : 2;
            const unsigned long* const header = static_cast<const unsigned long*>(complete->pvUserContext);
            m_Callbacks->OnSendComplete(outcome, complete->hAsyncOp, complete->dwSendTime, header[1], context);
            m_Allocator->Free(complete->pvUserContext);
            break;
        }
        case DPN_MSGID_TERMINATE_SESSION:
        {
            const DPNMSG_TERMINATE_SESSION* const terminate = reinterpret_cast<const DPNMSG_TERMINATE_SESSION*>(item->body);
            unsigned long reason;
            if (terminate->hResultCode == GUN_DPN_HOST_TERMINATED)
                reason = 0;
            else if (terminate->hResultCode == GUN_DPN_CONNECTION_LOST)
                reason = 1;
            else
                reason = terminate->hResultCode != GUN_DPN_USER_CANCEL ? 3 : 2;
            CGunRecordReader* reader = nullptr;
            if (terminate->dwTerminateDataSize > 0)
                reader = new (std::nothrow) CGunRecordReader(static_cast<const unsigned char*>(terminate->pvTerminateData),
                                                             terminate->dwTerminateDataSize, &m_RecordContext, this);
            m_Callbacks->OnTerminateSession(reason, reader, context);
            if (reader != nullptr)
                delete reader;
            break;
        }
        default:
            break;
        }
    }
    else
    {
        result = E_INVALIDARG;
    }
    if (item->Field_0x00 == GUN_QUEUE_FLAG_KEEP_BODY)
        m_Allocator->Free(item->body);
    return result;
}

// 0x10030040
void* __stdcall CGunDP8Client::GetGlue()
{
    return m_Glue;
}

// 0x10030050
void __stdcall CGunDP8Client::SetGlue(void* newGlue)
{
    m_Glue = newGlue;
}

// 0x10030060: the enumeration of hosts. R1: not rebuilt (no path of the library enumerates).
HRESULT __stdcall CGunDP8Client::EnumHosts(void* arg1, void* arg2, void** asyncOut, void* arg4, void* arg5)
{
    (void)arg1;
    (void)arg2;
    (void)asyncOut;
    (void)arg4;
    (void)arg5;
    return E_NOTIMPL;
}

// 0x10030160: CancelAsyncOperation(Handle, 2), m_DirectPlay's enumeration cancel.
HRESULT __stdcall CGunDP8Client::CancelEnum(DWORD handle)
{
    return m_DirectPlay->CancelAsyncOperation(handle, 2);
}

// 0x10030180. Every enumeration is cancelled first (handle 0). Without AsyncOut the request is a
// local and the connect runs at once; with AsyncOut the original queues it as an asynchronous
// operation (0x100340e0), which no path of the library asks for (R1: not rebuilt). Only the
// address and the port are copied from HostPort.
HRESULT __stdcall CGunDP8Client::Connect(const char* host, GunHostPort hostPort, const GUID* application,
                                         const GUID* instance, void** asyncOut, DWORD* handleOut)
{
    CancelEnum(0);
    if (asyncOut != nullptr)
        return E_NOTIMPL;
    GunConnectRequest request;
    request.host = host;
    request.kind = 2;
    request.userDataSize = 0;
    request.userData = nullptr;
    std::memcpy(request.hostPort.address, hostPort.address, sizeof(hostPort.address));
    request.hostPort.port = hostPort.port;
    request.application = *application;
    request.instance = *instance;
    request.handleOut = handleOut;
    return DoConnect(&request);
}

// 0x100302e0: m_DirectPlay's Close(0), then the synthetic TERMINATE_SESSION posted to the queue
// (also when there is no m_DirectPlay object).
HRESULT __stdcall CGunDP8Client::Close(unsigned long unused)
{
    (void)unused;
    HRESULT result = S_OK;
    if (m_DirectPlay != nullptr)
        result = m_DirectPlay->Close(0);
    GunPostTerminateSession(GetQueue());
    return result;
}

// 0x10030310
void __stdcall CGunDP8Client::Destroy()
{
    delete this;
}

// 0x10030330: CancelAsyncOperation(Handle, 4), the send cancel.
HRESULT __stdcall CGunDP8Client::CancelSend(DWORD handle)
{
    return m_DirectPlay->CancelAsyncOperation(handle, 4);
}

// 0x10030350: CancelAsyncOperation(Handle, 1), the connect cancel.
HRESULT __stdcall CGunDP8Client::CancelConnect(DWORD handle)
{
    return m_DirectPlay->CancelAsyncOperation(handle, 1);
}

// 0x10030370: GetConnectionInfo and its copy (0x10033580). R1: not rebuilt (no caller).
HRESULT __stdcall CGunDP8Client::GetConnectionInfo(void* info)
{
    (void)info;
    return E_NOTIMPL;
}

// 0x100303b0
HRESULT __stdcall CGunDP8Client::NotSupported(void* argument)
{
    (void)argument;
    return E_FAIL;
}

// 0x100303c0. The first node's endpoint, read without a test for an empty list.
CGunEndpoint* __stdcall CGunDP8Client::GetServerEndpoint()
{
    CGunClientEndpoint* const endpoint = m_Endpoints.head->next->endpoint;
    if (endpoint == nullptr)
        return nullptr;
    return static_cast<CGunEndpoint*>(endpoint);
}

// 0x100303e0
HRESULT __stdcall CGunDP8Client::AddEndpoint(CGunEndpoint** endpoint)
{
    return GunAddEndpoint(endpoint, &m_Endpoints, static_cast<CGunDP8Sender*>(this), 0, m_Allocator);
}

// 0x10030410
void __stdcall CGunDP8Client::RemoveEndpoint(CGunEndpoint* endpoint)
{
    GunRemoveEndpoint(endpoint, &m_Endpoints);
}

// 0x10030430
double __stdcall CGunDP8Client::GetTimeA()
{
    return 0.0;
}

// 0x10030440
double __stdcall CGunDP8Client::GetTimeB()
{
    return 0.0;
}

// 0x10030450
CGunQueue* CGunDP8Client::GetQueue()
{
    return m_Queue;
}

// 0x10030610. The steps, each ending the connect when it fails (the transport is then closed
// with Close, which posts a TERMINATE_SESSION):
//   1. the device address and the host address (CoCreateInstance, the TCP/IP provider);
//   2. the host name (from the ANSI text, at most 64 characters, or the dotted IPv4 bytes) and
//      the port as the host address's components;
//   3. a free local UDP port, found with socket / bind(port 0) / getsockname / closesocket, as
//      the device address's port (skipped when the socket cannot be made or the port stays 0);
//   4. IDirectPlay8Client::Initialize again with the same arguments (its result unused), then
//      Connect(application description {0x48, DPNSESSION_CLIENT_SERVER, Instance, Application},
//      host, device, no security, no credentials, the request's user data, no context, the
//      handle, flags 0). DPNSUCCESS_PENDING counts as S_OK.
// The library sets no m_DirectPlay caps: 0x10030c80, called here with 3000, is empty.
HRESULT CGunDP8Client::DoConnect(GunConnectRequest* request)
{
    DPN_APPLICATION_DESC desc;
    std::memset(&desc, 0, sizeof(desc));
    desc.guidApplication = request->application;
    desc.guidInstance = request->instance;
    IDirectPlay8Address* hostAddress = nullptr;
    IDirectPlay8Address* deviceAddress = nullptr;
    DWORD port = 0;
    desc.dwSize = sizeof(DPN_APPLICATION_DESC);
    desc.dwFlags = DPNSESSION_CLIENT_SERVER;
    desc.pwszPassword = nullptr;
    DPNHANDLE handle;
    wchar_t hostText[0x40];
    HRESULT result = CoCreateInstance(GUN_CLSID_DIRECT_PLAY8_ADDRESS, nullptr, GUN_CLASS_CONTEXT, GUN_IID_DIRECT_PLAY8_ADDRESS,
                                      reinterpret_cast<void**>(&deviceAddress));
    if (result >= 0)
        result = deviceAddress->SetSP(&GUN_CLSID_TCP_IP_PROVIDER);
    if (result >= 0)
        result = CoCreateInstance(GUN_CLSID_DIRECT_PLAY8_ADDRESS, nullptr, GUN_CLASS_CONTEXT, GUN_IID_DIRECT_PLAY8_ADDRESS,
                                  reinterpret_cast<void**>(&hostAddress));
    if (result >= 0)
        result = hostAddress->SetSP(&GUN_CLSID_TCP_IP_PROVIDER);
    if (result >= 0)
    {
        if (request->host != nullptr)
            MultiByteToWideChar(CP_ACP, 0, request->host, -1, hostText, 0x40);
        else
            wsprintfW(hostText, g_GunDottedFormat, request->hostPort.address[0], request->hostPort.address[1],
                      request->hostPort.address[2], request->hostPort.address[3]);
        result = hostAddress->AddComponent(g_GunComponentHostName, hostText,
                                           (DWORD)wcslen(hostText) * 2 + 2, DPNA_DATATYPE_STRING);
        if (result >= 0)
        {
            port = request->hostPort.port;
            result = hostAddress->AddComponent(g_GunComponentPort, &port, sizeof(port), DPNA_DATATYPE_DWORD);
        }
        if (result >= 0)
        {
            const SOCKET socketObject = socket(AF_INET, SOCK_DGRAM, 0);
            if (socketObject != INVALID_SOCKET)
            {
                sockaddr_in local;
                std::memset(&local, 0, sizeof(local));
                local.sin_family = AF_INET;
                if (bind(socketObject, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) == 0)
                {
                    int length = sizeof(local);
                    if (getsockname(socketObject, reinterpret_cast<sockaddr*>(&local), &length) < 0)
                        local.sin_port = 0;
                }
                closesocket(socketObject);
                if (local.sin_port != 0)
                {
                    DWORD localPort = ntohs(local.sin_port);
                    result = deviceAddress->AddComponent(g_GunComponentPort, &localPort, sizeof(localPort),
                                                         DPNA_DATATYPE_DWORD);
                }
            }
            if (result >= 0)
            {
                NoOp(3000);
                m_DirectPlay->Initialize(this, &CGunDP8Client::MessageHandler, 0);
                result = m_DirectPlay->Connect(&desc, hostAddress, deviceAddress, nullptr, nullptr, request->userData,
                                             request->userDataSize, nullptr, &handle, 0);
                if (request->handleOut != nullptr)
                    *request->handleOut = handle;
                if (result == DPNSUCCESS_PENDING)
                    result = S_OK;
            }
        }
    }
    if (result < 0)
        Close(0);
    if (hostAddress != nullptr)
    {
        hostAddress->Release();
        hostAddress = nullptr;
    }
    if (deviceAddress != nullptr)
        deviceAddress->Release();
    return result;
}

// 0x100308f0. The averaged round trip: (old + m_DirectPlay's round trip) / 2; the glue gets half
// of it plus Value.
void CGunDP8Client::OnLatencyProbe(unsigned long value)
{
    DPN_CONNECTION_INFO info;
    info.dwSize = sizeof(DPN_CONNECTION_INFO);
    if (m_DirectPlay->GetConnectionInfo(&info, 0) >= 0)
    {
        m_RoundTrip = (m_RoundTrip + info.dwRoundTripLatencyMS) >> 1;
        m_Callbacks->OnLatency((m_RoundTrip >> 1) + value);
    }
}

// 0x10030940. Priority 0 asks m_DirectPlay for the low queue (4), 1 normal, 2 high, any other
// value for no queue (0).
HRESULT __stdcall CGunDP8Client::GetSendQueueInfo(DWORD* messages, DWORD* bytes, unsigned long priority)
{
    DWORD flags = 0;
    if (priority == 0)
        flags = 4;
    else if (priority == 1)
        flags = 1;
    else if (priority == 2)
        flags = 2;
    return m_DirectPlay->GetSendQueueInfo(messages, bytes, flags);
}

// 0x10030980
unsigned long __stdcall CGunDP8Client::GetKind()
{
    return 2;
}

// 0x10030990
unsigned long __stdcall CGunDP8Client::GetLocalPlayerID()
{
    return m_LocalPlayerID;
}

// 0x100309a0
void CGunDP8Client::OnCreatePlayer(const void* message)
{
    m_LocalPlayerID = static_cast<const DPNMSG_CREATE_PLAYER*>(message)->dpnidPlayer;
}

// 0x100309b0. State 1 notes the clock; state 2 takes the time since then out of the clock
// offset. Then the record's data (Offset bytes past the head, Length bytes) goes to the glue in a
// record reader, with the record's state and the address behind the head.
void CGunDP8Client::OnClockRecord(const GunClockRecord* record)
{
    if (record->Field_0x02 == 1)
    {
        m_ClockStart = GunClockNow();
        m_ClockPending = 1;
        NoOp((unsigned long)(-1));
    }
    else if (record->Field_0x02 == 2)
    {
        const double now = GunClockNow();
        m_ClockPending = 0;
        m_ClockOffset = m_ClockOffset - (now - m_ClockStart);
        NoOp(3000);
    }
    const unsigned char* const head = reinterpret_cast<const unsigned char*>(record);
    const unsigned char* const data = head + record->offset + sizeof(GunClockRecord);
    CGunRecordReader* reader = nullptr;
    if (record->length > 0)
        reader = new (std::nothrow) CGunRecordReader(data, record->length, &m_RecordContext, this);
    m_Callbacks->OnClockRecord(record->Field_0x02, head + sizeof(GunClockRecord), reader);
    // The original (0x10030c68) never frees the reader: every clock record with data leaks it.
    if (reader != nullptr)
        delete reader;
}

// 0x10030c80
void __stdcall CGunDP8Client::NoOp(unsigned long value)
{
    (void)value;
}

// 0x10030d50, on m_DirectPlay's threads. The message becomes an item {flags, kind, message id,
// size, message} of the transport queue:
//   RECEIVE: the time (timeGetTime) written over the sender id, the 0x18-byte structure copied
//     by the queue, DPNSUCCESS_PENDING returned: m_DirectPlay's buffer stays with the library until
//     HandleEvent returns it;
//   CONNECT_COMPLETE (the time written over dwSize) and TERMINATE_SESSION: the structure and its
//     data copied into one allocator block (flag 4), E_OUTOFMEMORY when that fails;
//   ENUM_HOSTS_RESPONSE: the same with the description, its two texts and the response data, the
//     sender's address AddRef'ed;
//   SEND_COMPLETE: the buffer freed here unless its completion flag asks for the item (0x14
//     bytes copied); RETURN_BUFFER: the buffer freed here, no item;
//   CREATE_PLAYER: the player id kept, the 0xc-byte structure queued;
//   ASYNC_OP_COMPLETE and every other message: nothing.
// The post's result is not looked at.
HRESULT WINAPI CGunDP8Client::MessageHandler(void* context, DWORD messageID, void* message)
{
    CGunDP8Client* const client = static_cast<CGunDP8Client*>(context);
    CGunQueue* const queue = client->GetQueue();
    HRESULT result = S_OK;
    Gun2::GUNQueueMessage item;
    item.Field_0x00 = 0;
    item.kind = messageID != DPN_MSGID_RECEIVE ? GUN_TRANSPORT_MESSAGE : GUN_TRANSPORT_RECEIVE;
    item.Field_0x08 = messageID;
    item.size = 0;
    item.body = static_cast<Gun2::GUNMessage*>(message);
    switch (messageID)
    {
    case DPN_MSGID_ASYNC_OP_COMPLETE:
        return result;
    case DPN_MSGID_RECEIVE:
        static_cast<DPNMSG_RECEIVE*>(message)->dpnidSender = timeGetTime();
        item.size = sizeof(DPNMSG_RECEIVE);
        result = DPNSUCCESS_PENDING;
        break;
    case DPN_MSGID_SEND_COMPLETE:
    {
        unsigned char* const header = static_cast<unsigned char*>(static_cast<DPNMSG_SEND_COMPLETE*>(message)->pvUserContext);
        if (header[8] == 0)
        {
            client->m_Allocator->Free(header);
            return result;
        }
        item.size = 0x14;
        break;
    }
    case DPN_MSGID_RETURN_BUFFER:
    {
        // DPNMSG_RETURN_BUFFER {dwSize, hResultCode, pvBuffer, pvUserContext}.
        unsigned char* const buffer = static_cast<unsigned char**>(message)[2];
        client->m_Allocator->Free(buffer - GUN_BUFFER_HEADER_SIZE);
        return result;
    }
    case DPN_MSGID_ENUM_HOSTS_RESPONSE:
    {
        DPNMSG_ENUM_HOSTS_RESPONSE* const response = static_cast<DPNMSG_ENUM_HOSTS_RESPONSE*>(message);
        DPN_APPLICATION_DESC* const desc = const_cast<DPN_APPLICATION_DESC*>(response->pApplicationDescription);
        const unsigned long nameSize = desc->pwszSessionName != nullptr ? lstrlenW(desc->pwszSessionName) * 2 + 2 : 0;
        const unsigned long passwordSize = desc->pwszPassword != nullptr ? lstrlenW(desc->pwszPassword) * 2 + 2 : 0;
        GunMessagePiece pieces[4];
        pieces[0].field = reinterpret_cast<void**>(const_cast<DPN_APPLICATION_DESC**>(&response->pApplicationDescription));
        pieces[0].size = sizeof(DPN_APPLICATION_DESC);
        pieces[1].field = reinterpret_cast<void**>(&desc->pwszSessionName);
        pieces[1].size = (unsigned short)nameSize;
        pieces[2].field = reinterpret_cast<void**>(&desc->pwszPassword);
        pieces[2].size = (unsigned short)passwordSize;
        pieces[3].field = &response->pvResponseData;
        pieces[3].size = response->dwResponseDataSize;
        void* const copy = GunCopyDpnMessage(message, sizeof(DPNMSG_ENUM_HOSTS_RESPONSE), pieces, 4, client->m_Allocator);
        if (copy == nullptr)
            return E_OUTOFMEMORY;
        item.body = static_cast<Gun2::GUNMessage*>(copy);
        item.Field_0x00 = GUN_QUEUE_FLAG_KEEP_BODY;
        response->pAddressSender->AddRef();
        break;
    }
    case DPN_MSGID_CONNECT_COMPLETE:
    {
        DPNMSG_CONNECT_COMPLETE* const complete = static_cast<DPNMSG_CONNECT_COMPLETE*>(message);
        complete->dwSize = timeGetTime();
        GunMessagePiece piece;
        piece.field = &complete->pvApplicationReplyData;
        piece.size = complete->dwApplicationReplyDataSize;
        void* const copy = GunCopyDpnMessage(message, sizeof(DPNMSG_CONNECT_COMPLETE), &piece, 1, client->m_Allocator);
        if (copy == nullptr)
            return E_OUTOFMEMORY;
        item.body = static_cast<Gun2::GUNMessage*>(copy);
        item.Field_0x00 = GUN_QUEUE_FLAG_KEEP_BODY;
        break;
    }
    case DPN_MSGID_TERMINATE_SESSION:
    {
        DPNMSG_TERMINATE_SESSION* const terminate = static_cast<DPNMSG_TERMINATE_SESSION*>(message);
        GunMessagePiece piece;
        piece.field = &terminate->pvTerminateData;
        piece.size = terminate->dwTerminateDataSize;
        void* const copy = GunCopyDpnMessage(message, sizeof(DPNMSG_TERMINATE_SESSION), &piece, 1, client->m_Allocator);
        if (copy == nullptr)
            return E_OUTOFMEMORY;
        item.body = static_cast<Gun2::GUNMessage*>(copy);
        item.Field_0x00 = GUN_QUEUE_FLAG_KEEP_BODY;
        break;
    }
    case DPN_MSGID_CREATE_PLAYER:
        client->OnCreatePlayer(message);
        item.size = sizeof(DPNMSG_CREATE_PLAYER);
        break;
    default:
        return S_OK;
    }
    if (queue != nullptr)
        queue->Post(&item);
    return result;
}
