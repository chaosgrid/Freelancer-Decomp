// The DirectPlay 8 client transport: creation and teardown, the connect, the send of an
// endpoint's buffer, DirectPlay's message handler and the processing of its messages.
//
// Retail: gundll.dll, CDP8Client (0x1002f850..0x10031050).

// winsock2.h before windows.h (which would bring winsock.h).
#include <winsock2.h>

#include "GunNetClient.h"

#include "GunMemory.h"
#include "GunNetAllocator.h"
#include "GunNetEndpoint.h"
#include "GunNetQueue.h"
#include "dplay8_min.h"
#include "gun_api.h"

#include <mmsystem.h>

#include <cstring>
#include <new>
#include <wchar.h>

namespace
{
    // The DirectPlay identifiers as the original holds them in .rdata.
    const GUID GunClsidDirectPlay8Client =   // 0x1004ae6c
        {0x743f1dc6, 0x5aba, 0x429f, {0x8b, 0xdf, 0xc5, 0x4d, 0x03, 0x25, 0x3d, 0xc2}};
    const GUID GunIidDirectPlay8Client =     // 0x1004ae3c
        {0x5102dacd, 0x241b, 0x11d3, {0xae, 0xa7, 0x00, 0x60, 0x97, 0xb0, 0x14, 0x11}};
    const GUID GunClsidDirectPlay8Address =  // 0x1004ae9c
        {0x934a9523, 0xa3ca, 0x4bc5, {0xad, 0xa0, 0xd6, 0xd9, 0x5d, 0x97, 0x94, 0x21}};
    const GUID GunIidDirectPlay8Address =    // 0x1004ae8c
        {0x83783300, 0x4063, 0x4c8a, {0x9d, 0xb3, 0x82, 0x83, 0x0a, 0x7f, 0xeb, 0x31}};
    const GUID GunClsidTcpIpProvider =       // 0x1004addc
        {0xebfe7ba0, 0x628d, 0x11d2, {0xae, 0x0f, 0x00, 0x60, 0x97, 0xb0, 0x14, 0x11}};

    // CoCreateInstance's context for every DirectPlay object: CLSCTX_ALL (0x17).
    constexpr DWORD GunClassContext = 0x17;

    // Address component names (.data 0x10051548, 0x1005155c) and the dotted form 0x10051568.
    const wchar_t GunComponentHostName[] = L"hostname";
    const wchar_t GunComponentPort[] = L"port";
    const wchar_t GunDottedFormat[] = L"%d.%d.%d.%d";

    // DirectPlay results the transport tells apart (0x1002fd55, 0x1002ff20, 0x1002ff71).
    constexpr HRESULT GunDpnHostRejected = static_cast<HRESULT>(0x80158260);
    constexpr HRESULT GunDpnConnectionLost = static_cast<HRESULT>(0x80158270);
    constexpr HRESULT GunDpnHostTerminated = static_cast<HRESULT>(0x80158480);
    constexpr HRESULT GunDpnSendResult1 = static_cast<HRESULT>(0x80158630);
    constexpr HRESULT GunDpnUserCancel = static_cast<HRESULT>(0x80158650);

    // The event-log entry of a failed CoCreateInstance (0x1002fa69): source "GunService"
    // (.data 0x1005153c), event id 0xC0000008.
    const char GunEventSource[] = "GunService";
    constexpr DWORD GunEventCreateFailed = 0xc0000008;

    // The size of a buffer's header in front of its data (0x1002fb2e, 0x10030e0b).
    constexpr unsigned long GunBufferHeaderSize = 0x0c;

    // The 16-bit offset of the record loops must move forward. Port: the original keeps going
    // when it does not (see the callers).
    bool IsProgress(unsigned long Offset, unsigned long Next)
    {
        return static_cast<unsigned short>(Next) > static_cast<unsigned short>(Offset);
    }
}

// 0x10030fd0
HRESULT __stdcall CGunDP8Client::Create(CGunDP8Client** Client, CGunAllocator* NewAllocator,
                                        CGunNetCallbacks* NewCallbacks, CGunQueue* NewQueue)
{
    CGunDP8Client* NewClient = nullptr;
    HRESULT Result;
    if (NewAllocator == nullptr || NewCallbacks == nullptr || Client == nullptr)
    {
        Result = E_INVALIDARG;
    }
    else
    {
        NewClient = new (std::nothrow) CGunDP8Client(NewAllocator, NewCallbacks, NewQueue);
        if (NewClient == nullptr)
        {
            Result = E_OUTOFMEMORY;
        }
        else
        {
            Result = NewClient->Init();
            if (Result < 0)
            {
                delete NewClient;
                NewClient = nullptr;
            }
        }
    }
    if (Client != nullptr)
        *Client = NewClient;
    return Result;
}

// 0x1002f850. The list's allocator byte is initialised from the low byte of the allocator
// argument (0x1002f8a2); the list's sentinel is a 12-byte block of operator new (not tested for
// null). +0x2c and the glue (+0x38) are not set.
CGunDP8Client::CGunDP8Client(CGunAllocator* NewAllocator, CGunNetCallbacks* NewCallbacks, CGunQueue* NewQueue)
{
    Allocator = NewAllocator;
    DirectPlay = nullptr;
    Callbacks = NewCallbacks;
    Queue = NewQueue;
    Endpoints.Allocator = static_cast<unsigned char>(reinterpret_cast<uintptr_t>(NewAllocator));
    FGunEndpointNode* const Sentinel = static_cast<FGunEndpointNode*>(GunAlloc(sizeof(FGunEndpointNode)));
    Sentinel->Next = Sentinel;
    Sentinel->Prev = Sentinel;
    Endpoints.Head = Sentinel;
    Endpoints.Size = 0;
    RoundTrip = 0;
    ClockOffset = 0.0;
    LocalPlayerId = 0;
    bClockPending = 0;
    ClockStart = 0.0;
    RecordContext.Kind = 0;
    RecordContext.Client = this;
    Allocator->AddRef();
    Queue->AddRef();
    AddEndpoint(nullptr);
}

// 0x1002f920. Close posts a TERMINATE_SESSION into the queue, which the queue frees when this
// releases its last reference.
CGunDP8Client::~CGunDP8Client()
{
    while (Endpoints.Size > 0)
    {
        FGunEndpointNode* const Node = Endpoints.Head->Next;
        if (Node->Endpoint != nullptr)
            delete Node->Endpoint;
        Node->Prev->Next = Node->Next;
        Node->Next->Prev = Node->Prev;
        GunFree(Node);
        --Endpoints.Size;
    }
    Close(0);
    if (DirectPlay != nullptr)
    {
        DirectPlay->Release();
        DirectPlay = nullptr;
    }
    if (Allocator != nullptr)
    {
        Allocator->Release();
        Allocator = nullptr;
    }
    if (Queue != nullptr)
    {
        Queue->Release();
        Queue = nullptr;
    }
    timeEndPeriod(1);
    for (FGunEndpointNode* Node = Endpoints.Head->Next; Node != Endpoints.Head;)
    {
        FGunEndpointNode* const Next = Node->Next;
        Node->Prev->Next = Node->Next;
        Node->Next->Prev = Node->Prev;
        GunFree(Node);
        --Endpoints.Size;
        Node = Next;
    }
    GunFree(Endpoints.Head);
    Endpoints.Head = nullptr;
    Endpoints.Size = 0;
}

// 0x1002fa40. The client is DirectPlay's context for every message.
HRESULT __stdcall CGunDP8Client::Init()
{
    HRESULT Result = CoCreateInstance(GunClsidDirectPlay8Client, nullptr, GunClassContext, GunIidDirectPlay8Client,
                                      reinterpret_cast<void**>(&DirectPlay));
    if (Result < 0)
        GunReportEventA(GunEventSource, GunEventCreateFailed, nullptr, nullptr);
    else
        Result = DirectPlay->Initialize(this, &CGunDP8Client::MessageHandler, 0);
    if (Result < 0 && DirectPlay != nullptr)
    {
        DirectPlay->Release();
        DirectPlay = nullptr;
    }
    return Result;
}

// 0x1002fab0 (on the send interface). The glue's hook may replace the data; the size handed to
// DirectPlay is the descriptor's in 16 bits. The buffer's header receives HeaderWord and the
// endpoint's completion flag and is DirectPlay's context for the send. A failed send frees the
// buffer. The async handle goes to the pointer the hook set (none does); before the send its
// variable holds the endpoint (the argument's slot, 0x1002fb4a).
HRESULT __stdcall CGunDP8Client::SendBuffer(CGunClientEndpoint* Endpoint, const DPN_BUFFER_DESC* Buffer,
                                            unsigned long Capacity, unsigned long Timeout, unsigned long Flags,
                                            unsigned long HeaderWord)
{
    unsigned char* Data = Buffer->pBufferData;
    unsigned long Size = static_cast<unsigned short>(Buffer->dwBufferSize);
    DWORD* HandleOut = nullptr;
    CGunEndpoint* const Interface = Endpoint != nullptr ? static_cast<CGunEndpoint*>(Endpoint) : nullptr;
    Callbacks->OnBeforeSend(Interface, &HandleOut, &Data, &Size, Capacity, this);
    DPN_BUFFER_DESC Send;
    Send.dwBufferSize = static_cast<unsigned short>(Size);
    Send.pBufferData = Data;
    if (Data != Buffer->pBufferData)
        Allocator->Free(Buffer->pBufferData);
    unsigned char* const Header = Data - GunBufferHeaderSize;
    reinterpret_cast<unsigned long*>(Header)[1] = HeaderWord;
    Header[8] = static_cast<CGunEndpoint*>(Endpoint)->GetCompletionFlag();
    DPNHANDLE Handle = static_cast<DPNHANDLE>(reinterpret_cast<uintptr_t>(Endpoint));
    HRESULT Result = DirectPlay->Send(&Send, 1, Timeout, Header, &Handle, Flags);
    if (Result == DPNSUCCESS_PENDING)
        Result = S_OK;
    else if (Result < 0)
        Endpoint->FreeBuffer();
    if (HandleOut != nullptr)
        *HandleOut = Handle;
    return Result;
}

// 0x1002fba0 (on the async interface): runs a queued request and frees it. Async requests are
// made only by the async forms of Connect and EnumHosts, which no path of the library uses.
HRESULT __stdcall CGunDP8Client::OnAsyncOp(void* Argument, void* Operation)
{
    (void)Argument;
    FGunConnectRequest* const Request = static_cast<FGunConnectRequest*>(Operation);
    HRESULT Result = E_FAIL;
    if (Request->Kind == 0)
        Result = E_NOTIMPL;   // R1: the enumeration 0x10030460 is not rebuilt.
    else if (Request->Kind == 2)
        Result = DoConnect(Request);
    GunFree(Request);
    return Result;
}

// 0x1002fc00: one item of the transport queue, on the dispatching thread.
//
// A RECEIVE: the glue's filter may replace the data; the records are handled one after the other
// at a 16-bit offset until it reaches the 16-bit size: transport records here, application data
// (the rest of the buffer) to the glue. The DirectPlay buffer is returned with ReturnBuffer at
// the end (at once when the filter replaced the data, whose copy is freed at the end).
//
// Another message: CONNECT_COMPLETE (result 0 connected, 2 refused by the host, 1 any other
// failure; the transport records at the start of the reply data handled, the rest handed to the
// glue in a record reader), ENUM_HOSTS_RESPONSE, SEND_COMPLETE (the buffer freed) and
// TERMINATE_SESSION (reason 0 host terminated, 1 connection lost, 2 closed by the library,
// 3 other) go to the glue. A message body the queue kept (flags exactly 4) is freed at the end.
HRESULT __stdcall CGunDP8Client::HandleEvent(Gun2::GUNQueueMessage* Item, unsigned long Context)
{
    HRESULT Result = S_OK;
    if (Item->Kind == GunTransport_Receive)
    {
        const DPNMSG_RECEIVE* const Receive = reinterpret_cast<const DPNMSG_RECEIVE*>(Item->Body);
        unsigned char* Data = Receive->pReceiveData;
        unsigned long Size = static_cast<unsigned short>(Receive->dwReceiveDataSize);
        const bool bKeep = Callbacks->OnReceiveFilter(&Data, &Size, Context);
        if (Data != Receive->pReceiveData)
            DirectPlay->ReturnBuffer(Receive->hBufferHandle, 0);
        if (bKeep)
        {
            unsigned long Offset = 0;
            if (static_cast<unsigned short>(Size) > 0)
            {
                do
                {
                    const unsigned char* const Record = Data + static_cast<unsigned short>(Offset);
                    unsigned long Taken;
                    if (*reinterpret_cast<const unsigned short*>(Record) <= 999)
                        Taken = GunHandleTransportRecord(Record, this, &RecordContext, Receive->dpnidSender);
                    else
                        Taken = Callbacks->OnReceive(Record, this, &RecordContext, Size - Offset, Context,
                                                     Receive->dpnidSender);
                    // The original (0x1002fcde) keeps going when the 16-bit offset does not move
                    // forward: a transport record of a type from 2 to 999 takes 0 bytes, and a
                    // clock record whose two lengths add up to 0xfff8 takes 0x10000; the loop then
                    // never ends. A record that wraps the offset back makes it handle the buffer
                    // again. The port ends the loop there and drops the rest of the buffer.
                    if (!IsProgress(Offset, Offset + Taken))
                        break;
                    Offset += Taken;
                } while (static_cast<unsigned short>(Offset) < static_cast<unsigned short>(Size));
            }
        }
        if (Data != Receive->pReceiveData)
            Allocator->Free(Data);
        else
            DirectPlay->ReturnBuffer(Receive->hBufferHandle, 0);
    }
    else if (Item->Kind == GunTransport_Message)
    {
        switch (Item->Field_0x08)
        {
        case DPN_MSGID_CONNECT_COMPLETE:
        {
            DPNMSG_CONNECT_COMPLETE* const Complete = reinterpret_cast<DPNMSG_CONNECT_COMPLETE*>(Item->Body);
            unsigned long Outcome = 0;
            if (Complete->hResultCode != S_OK)
                Outcome = Complete->hResultCode == GunDpnHostRejected ? 2 : 1;
            GunStripTransportRecords(reinterpret_cast<const unsigned char**>(const_cast<const void**>(&Complete->pvApplicationReplyData)),
                                     &Complete->dwApplicationReplyDataSize, this, &RecordContext, Complete->dwSize);
            CGunRecordReader* Reader = nullptr;
            if (Complete->dwApplicationReplyDataSize > 0)
                Reader = new (std::nothrow) CGunRecordReader(static_cast<const unsigned char*>(Complete->pvApplicationReplyData),
                                                             Complete->dwApplicationReplyDataSize, &RecordContext, this);
            Callbacks->OnConnectComplete(Complete->hAsyncOp, Outcome, Reader, Context);
            if (Reader != nullptr)
                delete Reader;
            break;
        }
        case DPN_MSGID_ENUM_HOSTS_RESPONSE:
        {
            DPNMSG_ENUM_HOSTS_RESPONSE* const Response = reinterpret_cast<DPNMSG_ENUM_HOSTS_RESPONSE*>(Item->Body);
            FGunHostPort Host;
            Result = GunAddressToHostPort(Response->pAddressSender, Host.Address);
            CGunRecordReader* Reader = nullptr;
            if (Response->dwResponseDataSize > 0)
                Reader = new (std::nothrow) CGunRecordReader(static_cast<const unsigned char*>(Response->pvResponseData),
                                                             Response->dwResponseDataSize, &RecordContext, this);
            const DPN_APPLICATION_DESC* const Desc = Response->pApplicationDescription;
            Callbacks->OnEnumHostsResponse(Host, Response->pvUserContext, Reader, Desc->pwszSessionName,
                                           Desc->guidInstance, Desc->guidApplication, Response->dwRoundTripLatencyMS,
                                           Context);
            if (Reader != nullptr)
                delete Reader;
            Response->pAddressSender->Release();
            break;
        }
        case DPN_MSGID_SEND_COMPLETE:
        {
            const DPNMSG_SEND_COMPLETE* const Complete = reinterpret_cast<const DPNMSG_SEND_COMPLETE*>(Item->Body);
            unsigned long Outcome;
            if (Complete->hResultCode == S_OK)
                Outcome = 0;
            else if (Complete->hResultCode == GunDpnSendResult1)
                Outcome = 1;
            else
                Outcome = Complete->hResultCode == GunDpnUserCancel ? 3 : 2;
            const unsigned long* const Header = static_cast<const unsigned long*>(Complete->pvUserContext);
            Callbacks->OnSendComplete(Outcome, Complete->hAsyncOp, Complete->dwSendTime, Header[1], Context);
            Allocator->Free(Complete->pvUserContext);
            break;
        }
        case DPN_MSGID_TERMINATE_SESSION:
        {
            const DPNMSG_TERMINATE_SESSION* const Terminate = reinterpret_cast<const DPNMSG_TERMINATE_SESSION*>(Item->Body);
            unsigned long Reason;
            if (Terminate->hResultCode == GunDpnHostTerminated)
                Reason = 0;
            else if (Terminate->hResultCode == GunDpnConnectionLost)
                Reason = 1;
            else
                Reason = Terminate->hResultCode != GunDpnUserCancel ? 3 : 2;
            CGunRecordReader* Reader = nullptr;
            if (Terminate->dwTerminateDataSize > 0)
                Reader = new (std::nothrow) CGunRecordReader(static_cast<const unsigned char*>(Terminate->pvTerminateData),
                                                             Terminate->dwTerminateDataSize, &RecordContext, this);
            Callbacks->OnTerminateSession(Reason, Reader, Context);
            if (Reader != nullptr)
                delete Reader;
            break;
        }
        default:
            break;
        }
    }
    else
    {
        Result = E_INVALIDARG;
    }
    if (Item->Field_0x00 == GunQueueFlag_KeepBody)
        Allocator->Free(Item->Body);
    return Result;
}

// 0x10030040
void* __stdcall CGunDP8Client::GetGlue()
{
    return Glue;
}

// 0x10030050
void __stdcall CGunDP8Client::SetGlue(void* NewGlue)
{
    Glue = NewGlue;
}

// 0x10030060: the enumeration of hosts. R1: not rebuilt (no path of the library enumerates).
HRESULT __stdcall CGunDP8Client::EnumHosts(void* Arg1, void* Arg2, void** AsyncOut, void* Arg4, void* Arg5)
{
    (void)Arg1;
    (void)Arg2;
    (void)AsyncOut;
    (void)Arg4;
    (void)Arg5;
    return E_NOTIMPL;
}

// 0x10030160: CancelAsyncOperation(Handle, 2), DirectPlay's enumeration cancel.
HRESULT __stdcall CGunDP8Client::CancelEnum(DWORD Handle)
{
    return DirectPlay->CancelAsyncOperation(Handle, 2);
}

// 0x10030180. Every enumeration is cancelled first (handle 0). Without AsyncOut the request is a
// local and the connect runs at once; with AsyncOut the original queues it as an asynchronous
// operation (0x100340e0), which no path of the library asks for (R1: not rebuilt). Only the
// address and the port are copied from HostPort.
HRESULT __stdcall CGunDP8Client::Connect(const char* Host, FGunHostPort HostPort, const GUID* Application,
                                         const GUID* Instance, void** AsyncOut, DWORD* HandleOut)
{
    CancelEnum(0);
    if (AsyncOut != nullptr)
        return E_NOTIMPL;
    FGunConnectRequest Request;
    Request.Host = Host;
    Request.Kind = 2;
    Request.UserDataSize = 0;
    Request.UserData = nullptr;
    std::memcpy(Request.HostPort.Address, HostPort.Address, sizeof(HostPort.Address));
    Request.HostPort.Port = HostPort.Port;
    Request.Application = *Application;
    Request.Instance = *Instance;
    Request.HandleOut = HandleOut;
    return DoConnect(&Request);
}

// 0x100302e0: DirectPlay's Close(0), then the synthetic TERMINATE_SESSION posted to the queue
// (also when there is no DirectPlay object).
HRESULT __stdcall CGunDP8Client::Close(unsigned long Unused)
{
    (void)Unused;
    HRESULT Result = S_OK;
    if (DirectPlay != nullptr)
        Result = DirectPlay->Close(0);
    GunPostTerminateSession(GetQueue());
    return Result;
}

// 0x10030310
void __stdcall CGunDP8Client::Destroy()
{
    delete this;
}

// 0x10030330: CancelAsyncOperation(Handle, 4), the send cancel.
HRESULT __stdcall CGunDP8Client::CancelSend(DWORD Handle)
{
    return DirectPlay->CancelAsyncOperation(Handle, 4);
}

// 0x10030350: CancelAsyncOperation(Handle, 1), the connect cancel.
HRESULT __stdcall CGunDP8Client::CancelConnect(DWORD Handle)
{
    return DirectPlay->CancelAsyncOperation(Handle, 1);
}

// 0x10030370: GetConnectionInfo and its copy (0x10033580). R1: not rebuilt (no caller).
HRESULT __stdcall CGunDP8Client::GetConnectionInfo(void* Info)
{
    (void)Info;
    return E_NOTIMPL;
}

// 0x100303b0
HRESULT __stdcall CGunDP8Client::NotSupported(void* Argument)
{
    (void)Argument;
    return E_FAIL;
}

// 0x100303c0. The first node's endpoint, read without a test for an empty list.
CGunEndpoint* __stdcall CGunDP8Client::GetServerEndpoint()
{
    CGunClientEndpoint* const Endpoint = Endpoints.Head->Next->Endpoint;
    if (Endpoint == nullptr)
        return nullptr;
    return static_cast<CGunEndpoint*>(Endpoint);
}

// 0x100303e0
HRESULT __stdcall CGunDP8Client::AddEndpoint(CGunEndpoint** Endpoint)
{
    return GunAddEndpoint(Endpoint, &Endpoints, static_cast<CGunDP8Sender*>(this), 0, Allocator);
}

// 0x10030410
void __stdcall CGunDP8Client::RemoveEndpoint(CGunEndpoint* Endpoint)
{
    GunRemoveEndpoint(Endpoint, &Endpoints);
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
    return Queue;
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
// The library sets no DirectPlay caps: 0x10030c80, called here with 3000, is empty.
HRESULT CGunDP8Client::DoConnect(FGunConnectRequest* Request)
{
    DPN_APPLICATION_DESC Desc;
    std::memset(&Desc, 0, sizeof(Desc));
    Desc.guidApplication = Request->Application;
    Desc.guidInstance = Request->Instance;
    IDirectPlay8Address* HostAddress = nullptr;
    IDirectPlay8Address* DeviceAddress = nullptr;
    DWORD Port = 0;
    Desc.dwSize = sizeof(DPN_APPLICATION_DESC);
    Desc.dwFlags = DPNSESSION_CLIENT_SERVER;
    Desc.pwszPassword = nullptr;
    DPNHANDLE Handle;
    wchar_t HostText[0x40];
    HRESULT Result = CoCreateInstance(GunClsidDirectPlay8Address, nullptr, GunClassContext, GunIidDirectPlay8Address,
                                      reinterpret_cast<void**>(&DeviceAddress));
    if (Result >= 0)
        Result = DeviceAddress->SetSP(&GunClsidTcpIpProvider);
    if (Result >= 0)
        Result = CoCreateInstance(GunClsidDirectPlay8Address, nullptr, GunClassContext, GunIidDirectPlay8Address,
                                  reinterpret_cast<void**>(&HostAddress));
    if (Result >= 0)
        Result = HostAddress->SetSP(&GunClsidTcpIpProvider);
    if (Result >= 0)
    {
        if (Request->Host != nullptr)
            MultiByteToWideChar(CP_ACP, 0, Request->Host, -1, HostText, 0x40);
        else
            wsprintfW(HostText, GunDottedFormat, Request->HostPort.Address[0], Request->HostPort.Address[1],
                      Request->HostPort.Address[2], Request->HostPort.Address[3]);
        Result = HostAddress->AddComponent(GunComponentHostName, HostText,
                                           static_cast<DWORD>(wcslen(HostText)) * 2 + 2, DPNA_DATATYPE_STRING);
        if (Result >= 0)
        {
            Port = Request->HostPort.Port;
            Result = HostAddress->AddComponent(GunComponentPort, &Port, sizeof(Port), DPNA_DATATYPE_DWORD);
        }
        if (Result >= 0)
        {
            const SOCKET Socket = socket(AF_INET, SOCK_DGRAM, 0);
            if (Socket != INVALID_SOCKET)
            {
                sockaddr_in Local;
                std::memset(&Local, 0, sizeof(Local));
                Local.sin_family = AF_INET;
                if (bind(Socket, reinterpret_cast<const sockaddr*>(&Local), sizeof(Local)) == 0)
                {
                    int Length = sizeof(Local);
                    if (getsockname(Socket, reinterpret_cast<sockaddr*>(&Local), &Length) < 0)
                        Local.sin_port = 0;
                }
                closesocket(Socket);
                if (Local.sin_port != 0)
                {
                    DWORD LocalPort = ntohs(Local.sin_port);
                    Result = DeviceAddress->AddComponent(GunComponentPort, &LocalPort, sizeof(LocalPort),
                                                         DPNA_DATATYPE_DWORD);
                }
            }
            if (Result >= 0)
            {
                NoOp(3000);
                DirectPlay->Initialize(this, &CGunDP8Client::MessageHandler, 0);
                Result = DirectPlay->Connect(&Desc, HostAddress, DeviceAddress, nullptr, nullptr, Request->UserData,
                                             Request->UserDataSize, nullptr, &Handle, 0);
                if (Request->HandleOut != nullptr)
                    *Request->HandleOut = Handle;
                if (Result == DPNSUCCESS_PENDING)
                    Result = S_OK;
            }
        }
    }
    if (Result < 0)
        Close(0);
    if (HostAddress != nullptr)
    {
        HostAddress->Release();
        HostAddress = nullptr;
    }
    if (DeviceAddress != nullptr)
        DeviceAddress->Release();
    return Result;
}

// 0x100308f0. The averaged round trip: (old + DirectPlay's round trip) / 2; the glue gets half
// of it plus Value.
void CGunDP8Client::OnLatencyProbe(unsigned long Value)
{
    DPN_CONNECTION_INFO Info;
    Info.dwSize = sizeof(DPN_CONNECTION_INFO);
    if (DirectPlay->GetConnectionInfo(&Info, 0) >= 0)
    {
        RoundTrip = (RoundTrip + Info.dwRoundTripLatencyMS) >> 1;
        Callbacks->OnLatency((RoundTrip >> 1) + Value);
    }
}

// 0x10030940. Priority 0 asks DirectPlay for the low queue (4), 1 normal, 2 high, any other
// value for no queue (0).
HRESULT __stdcall CGunDP8Client::GetSendQueueInfo(DWORD* Messages, DWORD* Bytes, unsigned long Priority)
{
    DWORD Flags = 0;
    if (Priority == 0)
        Flags = 4;
    else if (Priority == 1)
        Flags = 1;
    else if (Priority == 2)
        Flags = 2;
    return DirectPlay->GetSendQueueInfo(Messages, Bytes, Flags);
}

// 0x10030980
unsigned long __stdcall CGunDP8Client::GetKind()
{
    return 2;
}

// 0x10030990
unsigned long __stdcall CGunDP8Client::GetLocalPlayerId()
{
    return LocalPlayerId;
}

// 0x100309a0
void CGunDP8Client::OnCreatePlayer(const void* Message)
{
    LocalPlayerId = static_cast<const DPNMSG_CREATE_PLAYER*>(Message)->dpnidPlayer;
}

// 0x100309b0. State 1 notes the clock; state 2 takes the time since then out of the clock
// offset. Then the record's data (Offset bytes past the head, Length bytes) goes to the glue in a
// record reader, with the record's state and the address behind the head.
void CGunDP8Client::OnClockRecord(const FGunClockRecord* Record)
{
    if (Record->Field_0x02 == 1)
    {
        ClockStart = GunClockNow();
        bClockPending = 1;
        NoOp(static_cast<unsigned long>(-1));
    }
    else if (Record->Field_0x02 == 2)
    {
        const double Now = GunClockNow();
        bClockPending = 0;
        ClockOffset = ClockOffset - (Now - ClockStart);
        NoOp(3000);
    }
    const unsigned char* const Head = reinterpret_cast<const unsigned char*>(Record);
    const unsigned char* const Data = Head + Record->Offset + sizeof(FGunClockRecord);
    CGunRecordReader* Reader = nullptr;
    if (Record->Length > 0)
        Reader = new (std::nothrow) CGunRecordReader(Data, Record->Length, &RecordContext, this);
    Callbacks->OnClockRecord(Record->Field_0x02, Head + sizeof(FGunClockRecord), Reader);
    // The original (0x10030c68) never frees the reader: every clock record with data leaks it.
    if (Reader != nullptr)
        delete Reader;
}

// 0x10030c80
void __stdcall CGunDP8Client::NoOp(unsigned long Value)
{
    (void)Value;
}

// 0x10030d50, on DirectPlay's threads. The message becomes an item {flags, kind, message id,
// size, message} of the transport queue:
//   RECEIVE: the time (timeGetTime) written over the sender id, the 0x18-byte structure copied
//     by the queue, DPNSUCCESS_PENDING returned: DirectPlay's buffer stays with the library until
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
HRESULT WINAPI CGunDP8Client::MessageHandler(void* Context, DWORD MessageId, void* Message)
{
    CGunDP8Client* const Client = static_cast<CGunDP8Client*>(Context);
    CGunQueue* const Queue = Client->GetQueue();
    HRESULT Result = S_OK;
    Gun2::GUNQueueMessage Item;
    Item.Field_0x00 = 0;
    Item.Kind = MessageId != DPN_MSGID_RECEIVE ? GunTransport_Message : GunTransport_Receive;
    Item.Field_0x08 = MessageId;
    Item.Size = 0;
    Item.Body = static_cast<Gun2::GUNMessage*>(Message);
    switch (MessageId)
    {
    case DPN_MSGID_ASYNC_OP_COMPLETE:
        return Result;
    case DPN_MSGID_RECEIVE:
        static_cast<DPNMSG_RECEIVE*>(Message)->dpnidSender = timeGetTime();
        Item.Size = sizeof(DPNMSG_RECEIVE);
        Result = DPNSUCCESS_PENDING;
        break;
    case DPN_MSGID_SEND_COMPLETE:
    {
        unsigned char* const Header = static_cast<unsigned char*>(static_cast<DPNMSG_SEND_COMPLETE*>(Message)->pvUserContext);
        if (Header[8] == 0)
        {
            Client->Allocator->Free(Header);
            return Result;
        }
        Item.Size = 0x14;
        break;
    }
    case DPN_MSGID_RETURN_BUFFER:
    {
        // DPNMSG_RETURN_BUFFER {dwSize, hResultCode, pvBuffer, pvUserContext}.
        unsigned char* const Buffer = static_cast<unsigned char**>(Message)[2];
        Client->Allocator->Free(Buffer - GunBufferHeaderSize);
        return Result;
    }
    case DPN_MSGID_ENUM_HOSTS_RESPONSE:
    {
        DPNMSG_ENUM_HOSTS_RESPONSE* const Response = static_cast<DPNMSG_ENUM_HOSTS_RESPONSE*>(Message);
        DPN_APPLICATION_DESC* const Desc = const_cast<DPN_APPLICATION_DESC*>(Response->pApplicationDescription);
        const unsigned long NameSize = Desc->pwszSessionName != nullptr ? lstrlenW(Desc->pwszSessionName) * 2 + 2 : 0;
        const unsigned long PasswordSize = Desc->pwszPassword != nullptr ? lstrlenW(Desc->pwszPassword) * 2 + 2 : 0;
        FGunMessagePiece Pieces[4];
        Pieces[0].Field = reinterpret_cast<void**>(const_cast<DPN_APPLICATION_DESC**>(&Response->pApplicationDescription));
        Pieces[0].Size = sizeof(DPN_APPLICATION_DESC);
        Pieces[1].Field = reinterpret_cast<void**>(&Desc->pwszSessionName);
        Pieces[1].Size = static_cast<unsigned short>(NameSize);
        Pieces[2].Field = reinterpret_cast<void**>(&Desc->pwszPassword);
        Pieces[2].Size = static_cast<unsigned short>(PasswordSize);
        Pieces[3].Field = &Response->pvResponseData;
        Pieces[3].Size = Response->dwResponseDataSize;
        void* const Copy = GunCopyDpnMessage(Message, sizeof(DPNMSG_ENUM_HOSTS_RESPONSE), Pieces, 4, Client->Allocator);
        if (Copy == nullptr)
            return E_OUTOFMEMORY;
        Item.Body = static_cast<Gun2::GUNMessage*>(Copy);
        Item.Field_0x00 = GunQueueFlag_KeepBody;
        Response->pAddressSender->AddRef();
        break;
    }
    case DPN_MSGID_CONNECT_COMPLETE:
    {
        DPNMSG_CONNECT_COMPLETE* const Complete = static_cast<DPNMSG_CONNECT_COMPLETE*>(Message);
        Complete->dwSize = timeGetTime();
        FGunMessagePiece Piece;
        Piece.Field = &Complete->pvApplicationReplyData;
        Piece.Size = Complete->dwApplicationReplyDataSize;
        void* const Copy = GunCopyDpnMessage(Message, sizeof(DPNMSG_CONNECT_COMPLETE), &Piece, 1, Client->Allocator);
        if (Copy == nullptr)
            return E_OUTOFMEMORY;
        Item.Body = static_cast<Gun2::GUNMessage*>(Copy);
        Item.Field_0x00 = GunQueueFlag_KeepBody;
        break;
    }
    case DPN_MSGID_TERMINATE_SESSION:
    {
        DPNMSG_TERMINATE_SESSION* const Terminate = static_cast<DPNMSG_TERMINATE_SESSION*>(Message);
        FGunMessagePiece Piece;
        Piece.Field = &Terminate->pvTerminateData;
        Piece.Size = Terminate->dwTerminateDataSize;
        void* const Copy = GunCopyDpnMessage(Message, sizeof(DPNMSG_TERMINATE_SESSION), &Piece, 1, Client->Allocator);
        if (Copy == nullptr)
            return E_OUTOFMEMORY;
        Item.Body = static_cast<Gun2::GUNMessage*>(Copy);
        Item.Field_0x00 = GunQueueFlag_KeepBody;
        break;
    }
    case DPN_MSGID_CREATE_PLAYER:
        Client->OnCreatePlayer(Message);
        Item.Size = sizeof(DPNMSG_CREATE_PLAYER);
        break;
    default:
        return S_OK;
    }
    if (Queue != nullptr)
        Queue->Post(&Item);
    return Result;
}
