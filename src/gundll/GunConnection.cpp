// The connection object: creation, lifetime and QueryInterface, the IGunConnection methods
// (Initialize, Connect, Disconnect, status, DispatchQueue), the internal sink that handles the
// items of the event queue, sending a message, the field encryption and the handshake with the
// list server (transport events, ConnectRes, ConInfoRes).
//
// Retail: gundll.dll, CGunConnection (0x10001560..0x10001b0c, 0x10001b10, 0x10002880..0x10002ba4,
// 0x10006e90..0x1000746d), COM init object (0x10008070..0x100080c4).

#include "GunConnection.h"

#include "GunCrypto.h"
#include "GunMemory.h"
#include "GunMessageFactory.h"
#include "GunMessageFields.h"
#include "GunMessages.h"
#include "GunNetAllocator.h"
#include "GunNetGlue.h"
#include "GunNetQueue.h"
#include "GunText.h"
#include "gun_protocol.h"

#include <malloc.h>
#include <new>
#include <string.h>
#include <wchar.h>

const wchar_t GunProtocolVersion[] = L"3.3";

// 0x10008070
FGunComInit* GunComInitConstruct(FGunComInit* ComInit)
{
    ComInit->bAllocatorReady = 0;
    ComInit->bComInitialized = 0;
    ComInit->Field_0x02 = 0;
    return ComInit;
}

// 0x10008080
void GunComInitDestroy(FGunComInit* ComInit)
{
    if (ComInit->bComInitialized)
        CoUninitialize();
}

// 0x10008090. A failing CoInitializeEx (e.g. the thread is in a single-threaded apartment) is
// not an error; the flag stays clear and the destructor does not uninitialise.
HRESULT __stdcall GunComInitStart(FGunComInit* ComInit)
{
    if (CoInitializeEx(nullptr, COINIT_MULTITHREADED) >= 0)
        ComInit->bComInitialized = 1;
    if (GunCreateGlobalAllocator() == nullptr)
        return E_OUTOFMEMORY;
    ComInit->bAllocatorReady = 1;
    return S_OK;
}

namespace
{
    // The original's IGunFriends table (0x10049320) has 14 entries, the 14th NULL (0x10049354),
    // like its abstract base table (0x10049478). The compiler makes a table of 13 for the 13
    // methods; the first object copies it once, with the word in front of it (the run-time type
    // information), into a table with a 14th entry of zero.
    void* const* GunFriendsTable(const IGunFriends* Friends)
    {
        static void* Table[1 + 14];
        static const bool bFilled = [Friends]() {
            const void* const* const Compiled = *reinterpret_cast<const void* const* const*>(Friends);
            memcpy(Table, Compiled - 1, (1 + 13) * sizeof(void*));
            Table[1 + 13] = nullptr;
            return true;
        }();
        (void)bFilled;
        return Table + 1;
    }

    // Port-only: the transport event {GUN_TRANSPORT_SINK_RELEASED, sink, S_OK}, posted as the
    // sink's own events are ({0, 0, 0, 0x0c, &event}, copied by the queue).
    void PostSinkRelease(CGunEventQueue* queue, CNetSinkBase* sink)
    {
        FGunTransportEvent event;
        event.Kind = GUN_TRANSPORT_SINK_RELEASED;
        event.Sink = sink;
        event.Result = S_OK;
        Gun2::GUNQueueMessage item;
        item.Field_0x00 = 0;
        item.Kind = 0;
        item.Field_0x08 = 0;
        item.Size = sizeof(FGunTransportEvent);
        item.Body = reinterpret_cast<Gun2::GUNMessage*>(&event);
        queue->Post(&item);
    }

    // Port-only: empties the event queue in the destructor. The sink of each release event is
    // deleted; every other item is only freed by the queue, as its destructor would free it.
    class CSinkReleaseDrain : public CGunQueueHandler
    {
    public:
        HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage* item) override
        {
            const FGunTransportEvent* const event = reinterpret_cast<const FGunTransportEvent*>(item->Body);
            if (item->Kind == 0 && event->Kind == GUN_TRANSPORT_SINK_RELEASED)
                delete event->Sink;
            return S_OK;
        }
    };
}

// 0x10001560
HRESULT __stdcall CGunConnection::CreateInstance(IUnknown** Object)
{
    IUnknown* Interface = nullptr;
    CGunConnection* const Connection = new (std::nothrow) CGunConnection;
    if (Connection == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT Result = Connection->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&Interface));
    if (Result < 0)
        return Result;
    Connection->Release();
    *Object = Interface;
    return S_OK;
}

// 0x100015c0. AppGuid (+0x48) and the padding are not initialised.
CGunConnection::CGunConnection()
{
    RefCount = 1;
    bInitialized = 0;
    Allocator = nullptr;
    EventQueue = nullptr;
    Reader = nullptr;
    ComInit = nullptr;
    Sink = nullptr;
    Status = IGunConnection::StatusNone;
    LastError = S_OK;
    GameVersion = nullptr;
    AppGuidText = nullptr;
    Locale = 0;
    KeyName = nullptr;
    CryptContext = nullptr;
    SessionKey = nullptr;
    InitializeCriticalSection(&Lock);
    bHostDataDirty = 0;
    bFlushPosted = 0;
    ConnectionAttributes = nullptr;
    SessionItems = nullptr;
    LastSentItems = nullptr;
    bHttpBusy = 0;
    IGunFriends* const Friends = this;
    *reinterpret_cast<void* const**>(Friends) = GunFriendsTable(Friends);
}

// 0x100016c0. Disconnect is called directly (0x10001703). The context is released before the
// session key is destroyed (0x10001777, 0x1000178e): that last CryptDestroyKey then fails without
// harm.
CGunConnection::~CGunConnection()
{
    CGunConnection::Disconnect();
    if (EventQueue != nullptr)
    {
        // The queue is released without dispatching; the sinks of its release events are deleted
        // first (the original does not free them).
        CSinkReleaseDrain drain;
        while (EventQueue->Pop(&drain) != E_PENDING)
        {
        }
        EventQueue->Release();
    }
    if (Allocator != nullptr)
        Allocator->Release();
    if (ComInit != nullptr)
    {
        GunComInitDestroy(ComInit);
        GunFree(ComInit);
    }
    if (Sink != nullptr)
        delete Sink;
    GunFree(GameVersion);
    GunFree(AppGuidText);
    GunFree(KeyName);
    if (CryptContext != nullptr)
        delete CryptContext;
    if (SessionKey != nullptr)
        delete SessionKey;
    // The host tables (+0x8c, +0x90), freed as DestroySession (0x10004b40) frees them; the
    // original's destructor does not free them.
    if (SessionItems != nullptr)
    {
        GunDestroyItemList(SessionItems);
        GunFree(SessionItems);
    }
    if (ConnectionAttributes != nullptr)
        delete ConnectionAttributes;
    DeleteCriticalSection(&Lock);
}

// 0x10001810. The ids are compared in this order; the secondary interfaces are the object's
// base subobjects (+0x04..+0x1c).
HRESULT __stdcall CGunConnection::QueryInterface(REFIID Iid, void** Object)
{
    if (Object == nullptr)
        return E_INVALIDARG;
    IUnknown* Interface;
    if (Iid == IID_IUnknown)
        Interface = static_cast<IGunConnection*>(this);
    else if (Iid == IID_IGunConnection)
        Interface = static_cast<IGunConnection*>(this);
    else if (Iid == IID_IGunHttp)
        Interface = static_cast<IGunHttp*>(this);
    else if (Iid == IID_IGunAccount)
        Interface = static_cast<IGunAccount*>(this);
    else if (Iid == IID_IGunChat)
        Interface = static_cast<IGunChat*>(this);
    else if (Iid == IID_IGunFriends)
        Interface = static_cast<IGunFriends*>(this);
    else if (Iid == IID_IGunHost)
        Interface = static_cast<IGunHost*>(this);
    else if (Iid == IID_IGunBrowser)
        Interface = static_cast<IGunBrowser*>(this);
    else if (Iid == IID_IGunXml)
        Interface = static_cast<IGunXml*>(this);
    else
        return E_NOINTERFACE;
    AddRef();
    *Object = Interface;
    return S_OK;
}

// 0x100017c0
ULONG __stdcall CGunConnection::AddRef()
{
    InterlockedIncrement(&RefCount);
    return RefCount;
}

// 0x100017e0
ULONG __stdcall CGunConnection::Release()
{
    const long Count = InterlockedDecrement(&RefCount);
    if (Count == 0)
        delete this;
    return Count;
}

// 0x100019e0
HRESULT __stdcall CGunConnection::CreateQueue()
{
    CGunAllocator* NewAllocator = nullptr;
    CGunQueue* NewQueue = nullptr;
    HRESULT Result = CGunAllocator::Create(&NewAllocator);
    if (Result >= 0)
    {
        Result = CGunQueue::Create(&NewQueue, NewAllocator);
        if (Result >= 0)
        {
            Allocator = NewAllocator;
            EventQueue = NewQueue;
            return Result;
        }
    }
    if (NewAllocator != nullptr)
        GunFree(NewAllocator);
    if (NewQueue != nullptr)
        GunFree(NewQueue);
    return Result;
}

// 0x10001a70
HRESULT __stdcall CGunConnection::InitCom()
{
    FGunComInit* const NewComInit = static_cast<FGunComInit*>(GunAlloc(sizeof(FGunComInit)));
    if (NewComInit == nullptr)
        return E_OUTOFMEMORY;
    GunComInitConstruct(NewComInit);
    const HRESULT Result = GunComInitStart(NewComInit);
    if (Result >= 0)
    {
        ComInit = NewComInit;
    }
    else
    {
        GunComInitDestroy(NewComInit);
        GunFree(NewComInit);
    }
    return Result;
}

// 0x10002880. AppGuidIn is not checked. A failure after the queue or the COM init object was
// made leaves them in place (a further call makes new ones).
long __stdcall CGunConnection::Initialize(GUID* AppGuidIn, const wchar_t* GameVersionIn, unsigned long LocaleIn,
                                          const wchar_t* KeyNameIn)
{
    wchar_t* GuidText = nullptr;
    if (bInitialized)
        return GUN_E_ALREADYINITIALIZED;
    if (GameVersionIn == nullptr || KeyNameIn == nullptr)
        return E_INVALIDARG;
    HRESULT Result = CreateQueue();
    if (Result >= 0)
        Result = InitCom();
    if (Result >= 0)
        Result = GunGuidToWideAlloc(AppGuidIn, &GuidText);
    if (Result >= 0)
    {
        wchar_t* const VersionCopy = GunStrDupW(GameVersionIn);
        wchar_t* const KeyNameCopy = VersionCopy != nullptr ? GunStrDupW(KeyNameIn) : nullptr;
        if (KeyNameCopy != nullptr)
        {
            bInitialized = 1;
            AppGuid = *AppGuidIn;
            GameVersion = VersionCopy;
            KeyName = KeyNameCopy;
            AppGuidText = GuidText;
            Locale = LocaleIn;
            return Result;
        }
        Result = E_OUTOFMEMORY;
        GunFree(VersionCopy);
    }
    GunFree(GuidText);
    return Result;
}

// 0x10002980. A live sink is disconnected first, through the interface (0x100029c6), before Host
// is checked; the end of that old connection is handled by the next DispatchQueue and sets status
// 3 with a DisconnectEv while the new connection is under way (0x10006ee0 uses the sink only to
// decide whether to delete it). The new sink is kept at +0x3c also when the transport could not
// be created (0x10002a80); a connect that fails later is reported by the transport as an event.
long __stdcall CGunConnection::Connect(const char* Host, unsigned short Port)
{
    if (!bInitialized)
        return GUN_E_NOTINITIALIZED;
    if (Sink != nullptr)
        Disconnect();
    if (Host == nullptr)
        return E_INVALIDARG;
    CNetSink* const NewSink = new (std::nothrow) CNetSink(EventQueue);
    HRESULT Result;
    if (NewSink == nullptr)
    {
        Result = E_OUTOFMEMORY;
        Status = IGunConnection::StatusFailed;
        LastError = Result;
    }
    else
    {
        Result = CNetClientGlue::Create(ComInit, Host, Port, AppGuid, NewSink);
        if (Result < 0)
        {
            Status = IGunConnection::StatusFailed;
            LastError = Result;
        }
        else
        {
            Status = IGunConnection::StatusConnecting;
            Result = E_PENDING;
        }
    }
    Sink = NewSink;
    return Result;
}

// 0x10002aa0. The transport is closed at once (DirectPlay's Close, then the drain): every message
// still kept and then its end ({2, sink, 0xC112040D}) are posted to the event queue and reach the
// next DispatchQueue, where the end sets status 3 again and posts a DisconnectEv. Those items
// carry the sink's address, and the transport events are matched to the current sink by address
// (0x10006f62), so the sink is not deleted here.
// The host session (+0x90) stays; the copy last sent (+0x94) is freed, so the next HostData
// reports every item as new. The crypto context and the session key stay.
long __stdcall CGunConnection::Disconnect()
{
    if (!bInitialized)
        return GUN_E_NOTINITIALIZED;
    if (Sink == nullptr)
        return GUN_E_CLOSED;
    Sink->Close();
    // Close has freed the glue and the client. Their end event normally clears these pointers;
    // when it could not be queued the sink would keep them, and its destructor frees Field_0x04.
    Sink->Field_0x04 = nullptr;
    Sink->Endpoint = nullptr;
    Sink->Field_0x0c = nullptr;
    // The closed sink gets a release event behind its last event; OnTransportEvent deletes it
    // there. The original does not free the sink.
    PostSinkRelease(EventQueue, Sink);
    Sink = nullptr;
    FreeLastSentHostData();
    Status = IGunConnection::StatusDisconnected;
    return S_OK;
}

// 0x10002af0
long __stdcall CGunConnection::GetStatus(ConnectStatus* StatusOut)
{
    if (!bInitialized)
        return GUN_E_NOTINITIALIZED;
    if (StatusOut == nullptr)
        return E_INVALIDARG;
    *StatusOut = Status;
    return S_OK;
}

// 0x10002b20
long __stdcall CGunConnection::GetLastError()
{
    if (!bInitialized)
        return GUN_E_NOTINITIALIZED;
    return Status == IGunConnection::StatusFailed ? LastError : S_OK;
}

// 0x10002b50. The sink's Pump result is not used. Pop returns S_OK after each item handled,
// S_FALSE when the handler failed and E_PENDING when the queue is empty; the loop stops at the
// first result other than S_OK.
long __stdcall CGunConnection::DispatchQueue(Gun2::IGUNQueueRead* ReaderIn)
{
    if (!bInitialized)
    {
        Reader = nullptr;
        return GUN_E_NOTINITIALIZED;
    }
    Reader = ReaderIn;
    if (Sink != nullptr)
        Sink->Pump();
    HRESULT Result;
    do
    {
        Result = EventQueue->Pop(static_cast<CGunQueueHandler*>(this));
    } while (Result == S_OK);
    if (Result == E_PENDING)
        Result = S_OK;
    Reader = nullptr;
    return Result;
}

// 0x10006e90
HRESULT __stdcall CGunConnection::OnQueueItem(Gun2::GUNQueueMessage* Item)
{
    switch (Item->Kind)
    {
    case 0:
        return OnTransportEvent(reinterpret_cast<const FGunTransportEvent*>(Item->Body));
    case 1:
        return OnMessage(Item);
    case 2:
        return OnHostDataFlush();
    default:
        return S_OK;
    }
}

// 0x100073d0. ConnectRes and ConInfoRes are acted on in any status, also when no handshake runs
// (a repeated ConnectRes repeats the key exchange and sends ConInfo again; a ConInfoRes without
// a ConnectRes gives status 2). HostDataRes is dropped whatever its HR.
HRESULT __stdcall CGunConnection::OnMessage(Gun2::GUNQueueMessage* Item)
{
    CGunMessage* const Message = reinterpret_cast<CGunMessage*>(Item->Body);
    HRESULT Result = S_OK;
    switch (Message->Type)
    {
    case GunType_ConnectRes:
        Result = OnConnectRes(static_cast<CGunConnectResMsg*>(Message));
        break;
    case GunType_ConInfoRes:
        Result = OnConInfoRes(static_cast<CGunConInfoResMsg*>(Message));
        break;
    case GunType_HostDataRes:
        break;
    default:
        if (Reader != nullptr)
            Result = Reader->Read(Item);
        break;
    }
    delete Message;
    return Result;
}

// 0x10007450
HRESULT __stdcall CGunConnection::OnHostDataFlush()
{
    bFlushPosted = 0;
    if (bHostDataDirty)
        SendHostData();
    return S_OK;
}

namespace
{
    // Port-only helper: the queue item that hands a message to the reader, {4, 1, 0, 0, message},
    // which the original builds inline (0x10006f90, 0x1000735c); flag 4 makes the queue keep the
    // pointer.
    Gun2::GUNQueueMessage MessageItem(CGunMessage* Message)
    {
        Gun2::GUNQueueMessage Item;
        Item.Field_0x00 = 4;
        Item.Kind = 1;
        Item.Field_0x08 = 0;
        Item.Size = 0;
        Item.Body = reinterpret_cast<Gun2::GUNMessage*>(Message);
        return Item;
    }
}

// 0x10001970
HRESULT __stdcall CGunConnection::SendGunMessage(CGunMessage* Message)
{
    char* Bytes = nullptr;
    unsigned long Length = 0;
    HRESULT Result = GunSerializeMessage(Message, &Bytes, &Length);
    if (Result >= 0)
        Result = Sink->Send(Bytes, Length);
    if (Bytes != nullptr)
        GunFree(Bytes);
    return Result;
}

// 0x10001b10. The buffer is on the stack, 4 bytes per character and 12 more (_alloca, rounded up
// to 4 by the original): always enough for the UTF-8 text, which RC4 does not lengthen. The
// original keeps the length in one variable (the Text argument's slot) that Encrypt overwrites,
// so an encryption that fails with last error 0 - a success - sends the plain text.
HRESULT __stdcall CGunConnection::EncryptString(FGunBlob** Blob, const wchar_t* Text)
{
    FGunBlob* NewBlob = nullptr;
    const int Size = (int)wcslen(Text) * 4 + 0xc;
    BYTE* const Buffer = static_cast<BYTE*>(_alloca((Size + 3) & ~3));
    HRESULT Result;
    if (Buffer == nullptr)
    {
        Result = E_OUTOFMEMORY;
    }
    else
    {
        // The length lives in the Text argument's slot (0x10001b4b): when the conversion fails
        // without a last error, which counts as success, the slot still holds the text pointer
        // and Encrypt is given that value as the length.
        int Length = (int)reinterpret_cast<uintptr_t>(Text);
        Result = GunWideToUtf8(Text, reinterpret_cast<char*>(Buffer), Size, &Length);
        if (Result >= 0)
        {
            if (SessionKey == nullptr)
            {
                Result = GUN_E_NOTCONNECTED;
            }
            else
            {
                DWORD Written = (DWORD)Length;
                Result = SessionKey->Encrypt(Buffer, Written, (DWORD)Size, &Written);
                if (Result >= 0)
                {
                    Result = GunCreateBlob(&NewBlob, Written, Buffer);
                    if (Result >= 0)
                    {
                        *Blob = NewBlob;
                        NewBlob = nullptr;
                    }
                }
            }
        }
    }
    GunFree(NewBlob);
    return Result;
}

// 0x10006ee0. The Cx of Connect is the object's own address. The local event message is null
// when memory runs out; the original calls its Init all the same (0x10006f59, 0x10006fe8).
// Results of the event's Init and of the post are not used.
HRESULT __stdcall CGunConnection::OnTransportEvent(const FGunTransportEvent* Event)
{
    CGunConnectMsg Request;
    CNetSinkBase* const EventSink = Event->Sink;
    switch (Event->Kind)
    {
    case GunTransport_Connected:
    {
        HRESULT Result = Request.Init((unsigned long)reinterpret_cast<uintptr_t>(this), GunProtocolVersion);
        if (Result < 0)
            return Result;
        Result = SendGunMessage(&Request);
        if (Result < 0)
            return Result;
        break;
    }
    case GunTransport_ConnectFailed:
    {
        CGunConnectFailedEvMsg* const Failed = new (std::nothrow) CGunConnectFailedEvMsg;
        Failed->Init(0);
        if (Sink != nullptr && EventSink == Sink)
        {
            delete EventSink;
            Sink = nullptr;
        }
        const Gun2::GUNQueueMessage Item = MessageItem(Failed);
        EventQueue->Post(&Item);
        LastError = Event->Result;
        Status = IGunConnection::StatusFailed;
        break;
    }
    case GunTransport_Disconnected:
    {
        CGunDisconnectEvMsg* const Disconnected = new (std::nothrow) CGunDisconnectEvMsg;
        Disconnected->Init(0);
        if (Sink != nullptr && EventSink == Sink)
        {
            delete EventSink;
            Sink = nullptr;
        }
        const Gun2::GUNQueueMessage Item = MessageItem(Disconnected);
        EventQueue->Post(&Item);
        Status = IGunConnection::StatusDisconnected;
        break;
    }
    case GUN_TRANSPORT_SINK_RELEASED:
        // A sink closed by Disconnect: every event it posted has been handled, nothing refers to
        // it any more. The original does not free it.
        delete EventSink;
        break;
    default:
        break;
    }
    return S_OK;
}

// 0x100070b0. The steps, each ending the handshake when it fails (status unchanged):
//   1. the crypto context, created with the container "Gun2Key" and the Base provider on the
//      first ConnectRes and kept for the object's life (also when SetContainer fails);
//   2. the server's key blob imported as the context's exchange key;
//   3. four random bytes (CryptGenRandom);
//   4. the session key: RC4, 40 bits, exportable, from MD5 of the four random bytes followed by
//      the server's Random as four little-endian bytes;
//   5. the session key as a SIMPLEBLOB under the server's key;
//   6. the session key kept at +0x6c, the key name encrypted with it (EncryptString);
//   7. ConInfo {Cx of the ConnectRes, Locale, CdKey = the encrypted name, AppGuid text,
//      Random = the SIMPLEBLOB} sent.
// On a failure after step 4 the new session key is destroyed and +0x6c cleared (0x1000716f).
HRESULT __stdcall CGunConnection::OnConnectRes(CGunConnectResMsg* Message)
{
    CGunConInfoMsg Reply;
    DWORD ClientRandom = 0;
    FGunBlob* WrappedKey = nullptr;
    FGunBlob* CdKey = nullptr;
    CCryptKey* NewKey = nullptr;
    HRESULT Result;
    if (!Message->bReady)
    {
        Result = GUN_E_NOTINITIALIZED;
        goto Done;
    }
    {
        Result = Message->HR;
        const unsigned long Cx = Message->Cx;
        const DWORD ServerRandom = (DWORD)Message->Random;
        const FGunBlob* const ServerKey = Message->RsaKey;
        if (Result < 0)
        {
            Status = IGunConnection::StatusFailed;
            LastError = Result;
            goto Done;
        }
        if (CryptContext == nullptr)
        {
            CryptContext = new (std::nothrow) CCryptContext;
            if (CryptContext == nullptr)
            {
                Result = E_OUTOFMEMORY;
                goto Failed;
            }
            Result = CryptContext->SetContainer(GunCryptContainerName, true);
            if (Result < 0)
                goto Failed;
        }
        Result = CryptContext->ImportPublicKey(ServerKey);
        if (Result < 0)
            goto Failed;
        Result = CryptContext->GenRandom(sizeof(ClientRandom), reinterpret_cast<BYTE*>(&ClientRandom));
        if (Result < 0)
            goto Failed;
        Result = CryptContext->DeriveSessionKey(&NewKey, ClientRandom, ServerRandom);
        if (Result < 0)
            goto Failed;
        // The original keeps the session key of an earlier ConnectRes at +0x6c until it is
        // overwritten (0x10007249) or cleared (0x1000716f) below, and never destroys it: every
        // further key exchange of the object (a reconnect, or a server repeating ConnectRes) leaks
        // one key. The port destroys it here.
        if (SessionKey != nullptr)
        {
            delete SessionKey;
            SessionKey = nullptr;
        }
        Result = NewKey->ExportSimpleBlob(&WrappedKey);
        if (Result < 0)
            goto Failed;
        SessionKey = NewKey;
        Result = EncryptString(&CdKey, KeyName);
        if (Result < 0)
            goto Failed;
        Result = Reply.Init(Cx, (int)Locale, CdKey, AppGuidText, WrappedKey);
        if (Result < 0)
            goto Failed;
        Result = SendGunMessage(&Reply);
        if (Result < 0)
            goto Failed;
        NewKey = nullptr;
        goto Done;
    }
Failed:
    if (NewKey != nullptr)
    {
        SessionKey = nullptr;
        delete NewKey;
    }
Done:
    GunFree(WrappedKey);
    GunFree(CdKey);
    return Result;
}

// 0x100072b0
HRESULT __stdcall CGunConnection::OnConInfoRes(CGunConInfoResMsg* Message)
{
    if (!Message->bReady)
        return GUN_E_NOTINITIALIZED;
    HRESULT Result = Message->HR;
    const int Time = Message->Time;
    if (Result < 0)
    {
        Status = IGunConnection::StatusFailed;
        LastError = Result;
        return Result;
    }
    CGunConnectEvMsg* const Connected = new (std::nothrow) CGunConnectEvMsg;
    Connected->Init(0, Time);
    const Gun2::GUNQueueMessage Item = MessageItem(Connected);
    Result = EventQueue->Post(&Item);
    if (Result < 0)
    {
        Status = IGunConnection::StatusFailed;
    }
    else
    {
        Status = IGunConnection::StatusConnected;
        if (SessionItems != nullptr)
            ScheduleHostDataFlush();
    }
    return Result;
}
