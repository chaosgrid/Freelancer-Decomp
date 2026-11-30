// The network sink (its base: construction, destruction, the send of one message, close and
// pump; the derived sink's reports to the connection's queue) and the client glue between a sink
// and its DirectPlay client.
//
// Retail: gundll.dll, client glue (0x100080d0..0x1000846f, 0x10008c00..0x10008dbf), sink base
// (0x10008900..0x100089df), derived sink (0x1000c960..0x1000cb9f).

#include "GunNetGlue.h"

#include "GunMemory.h"
#include "GunMessageFactory.h"
#include "GunMessages.h"
#include "GunNetAllocator.h"
#include "GunNetEndpoint.h"
#include "gun_protocol.h"

#include <new>

GUID GGunInstanceGuid = {};

namespace
{
    // A transport event posted to the connection's queue (0x1000c9e0..0x1000cb1a): {0, 0, 0,
    // 0x0c, &event}, copied by the queue.
    HRESULT PostTransportEvent(CGunEventQueue* Queue, unsigned long Kind, CNetSinkBase* Sink, HRESULT Result)
    {
        FGunTransportEvent Event;
        Event.Kind = Kind;
        Event.Sink = Sink;
        Event.Result = Result;
        Gun2::GUNQueueMessage Item;
        Item.Field_0x00 = 0;
        Item.Kind = 0;
        Item.Field_0x08 = 0;
        Item.Size = sizeof(FGunTransportEvent);
        Item.Body = reinterpret_cast<Gun2::GUNMessage*>(&Event);
        return Queue->Post(&Item);
    }
}

// 0x10008900
CNetSinkBase::CNetSinkBase()
{
    Field_0x04 = nullptr;
    Endpoint = nullptr;
    Field_0x0c = nullptr;
}

// 0x10008920
CNetSinkBase::~CNetSinkBase()
{
    GunFree(Field_0x04);
}

// 0x10008940. The append's out argument is this function's own Sink argument slot (0x1000895d).
HRESULT __stdcall CNetSinkBase::Send(const char* Bytes, unsigned long Length)
{
    if (Endpoint == nullptr)
        return GUN_E_NOTCONNECTED;
    void* Out = this;
    HRESULT Result = Endpoint->Append(&Out, Bytes, Length);
    if (Result >= 0)
    {
        Result = Endpoint->Flush();
        if (Result < 0)
            Result = GUN_E_NOTCONNECTED;
    }
    return Result;
}

// 0x10008980
HRESULT __stdcall CNetSinkBase::Close()
{
    if (Field_0x04 != nullptr)
        return static_cast<CNetClientGlue*>(Field_0x04)->Close(false);
    HRESULT Result = S_OK;
    CGunDP8Transport* const Client = static_cast<CGunDP8Transport*>(Field_0x0c);
    if (Client != nullptr)
    {
        Field_0x04 = nullptr;
        Endpoint = nullptr;
        Field_0x0c = nullptr;
        Result = Client->Close(0);
    }
    return Result;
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
CNetSink::CNetSink(CGunEventQueue* NewQueue)
{
    Queue = NewQueue;
}

// 0x1000c980
CNetSinkBase* CNetSink::Clone()
{
    return new (std::nothrow) CNetSink(Queue);
}

// 0x1000c9e0
HRESULT __stdcall CNetSink::OnConnectResult(HRESULT Result)
{
    return PostTransportEvent(Queue, Result < 0 ? GunTransport_ConnectFailed : GunTransport_Connected, this, Result);
}

// 0x1000ca30
HRESULT __stdcall CNetSink::Slot_0x08(unsigned long Value)
{
    (void)Value;
    return PostTransportEvent(Queue, 3, this, S_OK);
}

// 0x1000cb20
HRESULT __stdcall CNetSink::OnReceive(const char* Data, unsigned long Length)
{
    CGunMessage* Message = nullptr;
    HRESULT Result = GunParseMessage(Data, Length, &Message);
    if (Result >= 0)
    {
        Gun2::GUNQueueMessage Item;
        Item.Field_0x00 = GunQueueFlag_KeepBody;
        Item.Kind = 1;
        Item.Field_0x08 = 0;
        Item.Size = 0;
        Item.Body = reinterpret_cast<Gun2::GUNMessage*>(Message);
        Result = Queue->Post(&Item);
        if (Result >= 0)
            return Result;
    }
    if (Message != nullptr)
        delete Message;
    return Result;
}

// 0x1000ca80
HRESULT __stdcall CNetSink::OnDisconnected(HRESULT Reason)
{
    return PostTransportEvent(Queue, GunTransport_Disconnected, this, Reason);
}

// 0x1000cad0
HRESULT __stdcall CNetSink::Slot_0x14(unsigned long Value)
{
    return PostTransportEvent(Queue, 4, this, static_cast<HRESULT>(Value));
}

// 0x100080d0. The client's Connect gets the host, {0, Port}, the application and the instance
// GUID (.data 0x1005502c), no async request and no handle. On a failure the glue block is freed
// (no destructor), the client closed and deleted, the queue released.
HRESULT __stdcall CNetClientGlue::Create(const FGunComInit* ComInit, const char* Host, unsigned long Port,
                                         GUID Application, CNetSinkBase* Sink)
{
    GUID Instance = GGunInstanceGuid;
    CGunDP8Client* Client = nullptr;
    CGunQueue* Queue = nullptr;
    if (!ComInit->bAllocatorReady)
        return GUN_E_CONNECTFAILED;
    HRESULT Result;
    CNetClientGlue* const Glue = new (std::nothrow) CNetClientGlue;
    if (Glue == nullptr)
    {
        Result = E_OUTOFMEMORY;
    }
    else
    {
        Glue->Sink = nullptr;
        Glue->Queue = nullptr;
        Glue->bPumping = false;
        Glue->bCloseRequested = false;
        Glue->bClosed = false;
        Glue->Client = nullptr;
        Glue->ConnectHandle = 0;
        Result = CGunQueue::Create(&Queue, GGunAllocator);
        if (Result >= 0)
            Result = CGunDP8Client::Create(&Client, GGunAllocator, &Glue->Callbacks, Queue);
        if (Result >= 0)
        {
            FGunHostPort HostPort;
            HostPort.Address[0] = 0;
            HostPort.Address[1] = 0;
            HostPort.Address[2] = 0;
            HostPort.Address[3] = 0;
            HostPort.Port = static_cast<unsigned short>(Port);
            HostPort.Pad = 0;
            Result = Client->Connect(Host, HostPort, &Application, &Instance, nullptr, nullptr);
        }
        if (Result >= 0)
        {
            Client->SetGlue(Glue);
            Glue->Client = Client;
            Glue->Sink = Sink;
            Sink->Field_0x04 = Glue;
            CGunEndpoint* const Endpoint = Client->GetServerEndpoint();
            if (Glue->Sink != nullptr)
            {
                Glue->Sink->Endpoint = Endpoint;
                Glue->Sink->Field_0x0c = static_cast<CGunDP8Transport*>(Client);
            }
            if (Endpoint != nullptr)
            {
                Endpoint->SetField_0x0c(0);
                Endpoint->SetAutoFlush(1);
            }
            Glue->Queue = Queue;
            return S_OK;
        }
        GunFree(Glue);
    }
    if (Client != nullptr)
    {
        Client->Close(0);
        Client->Destroy();
        Client = nullptr;
    }
    if (Queue != nullptr)
        Queue->Release();
    if (Result >= 0)
        return Result;
    return GUN_E_CONNECTFAILED;
}

// 0x10008340. From the caller (bFromTransport false) the connect is cancelled when a handle is
// held and the client closed (DirectPlay's Close(0); a TERMINATE_SESSION is posted to the
// transport queue). Inside Pump only the request is noted. Otherwise the glue drains the
// transport queue (the posted TERMINATE_SESSION reports the end to the sink; kept RECEIVE buffers
// are returned to the closed DirectPlay object), releases it, deletes the client and frees
// itself (no destructor). Returns the client's Close result.
HRESULT CNetClientGlue::Close(bool bFromTransport)
{
    HRESULT Result = S_OK;
    if (bClosed)
        return Result;
    if (!bFromTransport && Client != nullptr)
    {
        if (ConnectHandle != 0)
        {
            Client->CancelConnect(ConnectHandle);
            ConnectHandle = 0;
        }
        Result = Client->Close(0);
    }
    if (bPumping)
    {
        bCloseRequested = true;
        return Result;
    }
    bClosed = true;
    if (Queue != nullptr)
    {
        while (Queue->Pop(&QueueHandler) >= 0)
        {
        }
        Queue->Release();
        Queue = nullptr;
    }
    if (Client != nullptr)
    {
        Client->Destroy();
        Client = nullptr;
    }
    GunFree(this);
    return Result;
}

// 0x100083f0. A Close requested meanwhile is carried out after the queue ran empty.
HRESULT CNetClientGlue::Pump()
{
    if (Queue == nullptr)
        return GUN_E_NOTINITIALIZED;
    bPumping = true;
    while (Queue->Pop(&QueueHandler) >= 0)
    {
    }
    bPumping = false;
    if (bCloseRequested)
    {
        bClosed = true;
        if (Queue != nullptr)
        {
            while (Queue->Pop(&QueueHandler) >= 0)
            {
            }
            Queue->Release();
            Queue = nullptr;
        }
        if (Client != nullptr)
        {
            Client->Destroy();
            Client = nullptr;
        }
        GunFree(this);
    }
    return S_OK;
}

CNetClientGlue* CNetClientGlue::FCallbacks::Glue()
{
    return reinterpret_cast<CNetClientGlue*>(reinterpret_cast<char*>(this) - offsetof(CNetClientGlue, Callbacks));
}

CNetClientGlue* CNetClientGlue::FQueueHandler::Glue()
{
    return reinterpret_cast<CNetClientGlue*>(reinterpret_cast<char*>(this) - offsetof(CNetClientGlue, QueueHandler));
}

CNetClientGlue* CNetClientGlue::FReplySink::Glue()
{
    return reinterpret_cast<CNetClientGlue*>(reinterpret_cast<char*>(this) - offsetof(CNetClientGlue, ReplySink));
}

// 0x10008d10. Only the low 16 bits of the result count for the caller.
unsigned long __stdcall CNetClientGlue::FCallbacks::OnReceive(const unsigned char* Data, CGunDP8Client* Client,
                                                              FGunRecordContext* RecordContext, unsigned long Length,
                                                              unsigned long Context, unsigned long Time)
{
    (void)Client;
    (void)RecordContext;
    (void)Context;
    (void)Time;
    const unsigned short Count = static_cast<unsigned short>(Length);
    CNetSinkBase* const Sink = Glue()->Sink;
    if (Sink != nullptr)
        Sink->OnReceive(reinterpret_cast<const char*>(Data), Count);
    return Count;
}

// 0x10008c00. The connect handle is cleared and the reply data's records are dispatched first.
// Unless the glue is closed, the sink gets S_OK, 0xC1120401 (failed) or E_ACCESSDENIED (refused);
// on a failure the sink's pointers are cleared before and the glue closes itself after.
void __stdcall CNetClientGlue::FCallbacks::OnConnectComplete(unsigned long AsyncHandle, unsigned long Result,
                                                             CGunRecordReader* ReplyData, unsigned long Context)
{
    (void)AsyncHandle;
    (void)Context;
    CNetClientGlue* const Self = Glue();
    Self->ConnectHandle = 0;
    if (ReplyData != nullptr)
        ReplyData->Dispatch(&Self->ReplySink, 0);
    if (Self->bClosed)
        return;
    HRESULT Error = S_OK;
    if (Result == 1)
        Error = GUN_E_CONNECTFAILED;
    else if (Result == 2)
        Error = E_ACCESSDENIED;
    CNetSinkBase* const Sink = Self->Sink;
    if (Sink != nullptr)
    {
        if (Result != 0)
        {
            Sink->Field_0x04 = nullptr;
            Sink->Endpoint = nullptr;
            Sink->Field_0x0c = nullptr;
        }
        Sink->OnConnectResult(Error);
    }
    if (Result != 0)
        Self->Close(true);
}

// 0x100082c0
void __stdcall CNetClientGlue::FCallbacks::OnEnumHostsResponse(FGunHostPort Host, void* UserContext,
                                                               CGunRecordReader* ResponseData, const wchar_t* SessionName,
                                                               GUID Instance, GUID Application, unsigned long RoundTrip,
                                                               unsigned long Context)
{
    (void)Host;
    (void)UserContext;
    (void)ResponseData;
    (void)SessionName;
    (void)Instance;
    (void)Application;
    (void)RoundTrip;
    (void)Context;
}

// 0x100082d0
void __stdcall CNetClientGlue::FCallbacks::OnBeforeSend(CGunEndpoint* Endpoint, DWORD** HandleOut, unsigned char** Data,
                                                        unsigned long* Size, unsigned long Capacity, CGunDP8Client* Client)
{
    (void)Endpoint;
    (void)HandleOut;
    (void)Data;
    (void)Size;
    (void)Capacity;
    (void)Client;
}

// 0x100082e0
bool __stdcall CNetClientGlue::FCallbacks::OnReceiveFilter(unsigned char** Data, unsigned long* Size,
                                                           unsigned long Context)
{
    (void)Data;
    (void)Size;
    (void)Context;
    return true;
}

// 0x100082f0
void __stdcall CNetClientGlue::FCallbacks::Slot_0x14(unsigned long Arg1, unsigned long Arg2, unsigned long Arg3,
                                                     unsigned long Arg4)
{
    (void)Arg1;
    (void)Arg2;
    (void)Arg3;
    (void)Arg4;
}

// 0x10008300
void __stdcall CNetClientGlue::FCallbacks::OnSendComplete(unsigned long Result, unsigned long AsyncHandle,
                                                          unsigned long SendTime, unsigned long HeaderWord,
                                                          unsigned long Context)
{
    (void)Result;
    (void)AsyncHandle;
    (void)SendTime;
    (void)HeaderWord;
    (void)Context;
}

// 0x10008c90. The terminate data is not looked at. The sink's pointers are cleared, the sink gets
// the reason (0 host terminated 0xC112040E, 1 connection lost 0xC112040C, 2 closed by the library
// 0xC112040D, 3 other 0xC112040F) and is forgotten; then the glue closes itself.
void __stdcall CNetClientGlue::FCallbacks::OnTerminateSession(unsigned long Reason, CGunRecordReader* TerminateData,
                                                              unsigned long Context)
{
    (void)TerminateData;
    (void)Context;
    HRESULT Error = S_OK;
    switch (Reason)
    {
    case 0:
        Error = GUN_E_DROPPED_0E;
        break;
    case 1:
        Error = GUN_E_DROPPED_0C;
        break;
    case 2:
        Error = GUN_E_DROPPED_0D;
        break;
    case 3:
        Error = GUN_E_DROPPED_0F;
        break;
    default:
        break;
    }
    CNetClientGlue* const Self = Glue();
    CNetSinkBase* const Sink = Self->Sink;
    if (Sink != nullptr)
    {
        Sink->Field_0x04 = nullptr;
        Sink->Endpoint = nullptr;
        Sink->Field_0x0c = nullptr;
        Sink->OnDisconnected(Error);
        Self->Sink = nullptr;
    }
    Self->Close(true);
}

// 0x10008320
void __stdcall CNetClientGlue::FCallbacks::OnClockRecord(unsigned long State, const unsigned char* Record,
                                                         CGunRecordReader* Data)
{
    (void)State;
    (void)Record;
    (void)Data;
}

// 0x10008330
void __stdcall CNetClientGlue::FCallbacks::OnLatency(unsigned long Value)
{
    (void)Value;
}

// 0x10008d90
HRESULT __stdcall CNetClientGlue::FQueueHandler::OnQueueItem(Gun2::GUNQueueMessage* Item)
{
    if (Item->Kind == GunTransport_Receive || Item->Kind == GunTransport_Message)
    {
        CGunDP8Client* const Client = Glue()->Client;
        if (Client != nullptr)
            Client->HandleEvent(Item, 0);
    }
    return S_OK;
}

// 0x10008d50
unsigned long __stdcall CNetClientGlue::FReplySink::OnRecord(const unsigned char* Record, CGunDP8Client* Client,
                                                             FGunRecordContext* Context, unsigned long Length,
                                                             unsigned long Time)
{
    (void)Client;
    (void)Context;
    (void)Time;
    const unsigned short Count = static_cast<unsigned short>(Length);
    CNetSinkBase* const Sink = Glue()->Sink;
    if (Sink != nullptr)
        Sink->OnReceive(reinterpret_cast<const char*>(Record), Count);
    return Count;
}
