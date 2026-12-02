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
#include "GunDll/Protocol.h"

#include <malloc.h>
#include <new>
#include <string.h>
#include <wchar.h>

const wchar_t g_GunProtocolVersion[] = L"3.3";

// 0x10008070
GunComInit* GunComInitConstruct(GunComInit* comInit)
{
    comInit->allocatorReady = 0;
    comInit->comInitialized = 0;
    comInit->Field_0x02 = 0;
    return comInit;
}

// 0x10008080
void GunComInitDestroy(GunComInit* comInit)
{
    if (comInit->comInitialized)
        CoUninitialize();
}

// 0x10008090. A failing CoInitializeEx (e.g. the thread is in a single-threaded apartment) is
// not an error; the flag stays clear and the destructor does not uninitialise.
HRESULT __stdcall GunComInitStart(GunComInit* comInit)
{
    if (CoInitializeEx(nullptr, COINIT_MULTITHREADED) >= 0)
        comInit->comInitialized = 1;
    if (GunCreateGlobalAllocator() == nullptr)
        return E_OUTOFMEMORY;
    comInit->allocatorReady = 1;
    return S_OK;
}

namespace
{
    // The original's IGunFriends table (0x10049320) has 14 entries, the 14th NULL (0x10049354),
    // like its abstract base table (0x10049478). The compiler makes a table of 13 for the 13
    // methods; the first object copies it once, with the word in front of it (the run-time type
    // information), into a table with a 14th entry of zero.
    void* const* GunFriendsTable(const IGunFriends* friends)
    {
        static void* table[1 + 14];
        static const bool filled = [friends]() {
            const void* const* const compiled = *reinterpret_cast<const void* const* const*>(friends);
            memcpy(table, compiled - 1, (1 + 13) * sizeof(void*));
            table[1 + 13] = nullptr;
            return true;
        }();
        (void)filled;
        return table + 1;
    }

    // Port-only: the transport event {GUN_TRANSPORT_SINK_RELEASED, sink, S_OK}, posted as the
    // sink's own events are ({0, 0, 0, 0x0c, &event}, copied by the queue).
    void PostSinkRelease(CGunEventQueue* queue, CNetSinkBase* sink)
    {
        GunTransportEvent event;
        event.kind = GUN_TRANSPORT_SINK_RELEASED;
        event.sink = sink;
        event.result = S_OK;
        Gun2::GUNQueueMessage item;
        item.Field_0x00 = 0;
        item.kind = 0;
        item.Field_0x08 = 0;
        item.size = sizeof(GunTransportEvent);
        item.body = reinterpret_cast<Gun2::GUNMessage*>(&event);
        queue->Post(&item);
    }

    // Port-only: empties the event queue in the destructor. The sink of each release event is
    // deleted; every other item is only freed by the queue, as its destructor would free it.
    class CSinkReleaseDrain : public CGunQueueHandler
    {
    public:
        HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage* item) override
        {
            const GunTransportEvent* const event = reinterpret_cast<const GunTransportEvent*>(item->body);
            if (item->kind == 0 && event->kind == GUN_TRANSPORT_SINK_RELEASED)
                delete event->sink;
            return S_OK;
        }
    };
}

// 0x10001560
HRESULT __stdcall CGunConnection::CreateInstance(IUnknown** object)
{
    IUnknown* interfaceObject = nullptr;
    CGunConnection* const connection = new (std::nothrow) CGunConnection;
    if (connection == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT result = connection->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&interfaceObject));
    if (result < 0)
        return result;
    connection->Release();
    *object = interfaceObject;
    return S_OK;
}

// 0x100015c0. m_AppGUID (+0x48) and the padding are not initialised.
CGunConnection::CGunConnection()
{
    m_RefCount = 1;
    m_Initialized = 0;
    m_Allocator = nullptr;
    m_EventQueue = nullptr;
    m_Reader = nullptr;
    m_ComInit = nullptr;
    m_Sink = nullptr;
    m_Status = IGunConnection::STATUS_NONE;
    m_LastError = S_OK;
    m_GameVersion = nullptr;
    m_AppGUIDText = nullptr;
    m_Locale = 0;
    m_KeyName = nullptr;
    m_CryptContext = nullptr;
    m_SessionKey = nullptr;
    InitializeCriticalSection(&m_Lock);
    m_HostDataDirty = 0;
    m_FlushPosted = 0;
    m_ConnectionAttributes = nullptr;
    m_SessionItems = nullptr;
    m_LastSentItems = nullptr;
    m_HTTPBusy = 0;
    IGunFriends* const friends = this;
    *reinterpret_cast<void* const**>(friends) = GunFriendsTable(friends);
}

// 0x100016c0. Disconnect is called directly (0x10001703). The context is released before the
// session key is destroyed (0x10001777, 0x1000178e): that last CryptDestroyKey then fails without
// harm.
CGunConnection::~CGunConnection()
{
    CGunConnection::Disconnect();
    if (m_EventQueue != nullptr)
    {
        // The queue is released without dispatching; the sinks of its release events are deleted
        // first (the original does not free them).
        CSinkReleaseDrain drain;
        while (m_EventQueue->Pop(&drain) != E_PENDING)
        {
        }
        m_EventQueue->Release();
    }
    if (m_Allocator != nullptr)
        m_Allocator->Release();
    if (m_ComInit != nullptr)
    {
        GunComInitDestroy(m_ComInit);
        GunFree(m_ComInit);
    }
    if (m_Sink != nullptr)
        delete m_Sink;
    GunFree(m_GameVersion);
    GunFree(m_AppGUIDText);
    GunFree(m_KeyName);
    if (m_CryptContext != nullptr)
        delete m_CryptContext;
    if (m_SessionKey != nullptr)
        delete m_SessionKey;
    // The host tables (+0x8c, +0x90), freed as DestroySession (0x10004b40) frees them; the
    // original's destructor does not free them.
    if (m_SessionItems != nullptr)
    {
        GunDestroyItemList(m_SessionItems);
        GunFree(m_SessionItems);
    }
    if (m_ConnectionAttributes != nullptr)
        delete m_ConnectionAttributes;
    DeleteCriticalSection(&m_Lock);
}

// 0x10001810. The ids are compared in this order; the secondary interfaces are the object's
// base subobjects (+0x04..+0x1c).
HRESULT __stdcall CGunConnection::QueryInterface(REFIID iid, void** object)
{
    if (object == nullptr)
        return E_INVALIDARG;
    IUnknown* interfaceObject;
    if (iid == IID_IUnknown)
        interfaceObject = static_cast<IGunConnection*>(this);
    else if (iid == IID_IGunConnection)
        interfaceObject = static_cast<IGunConnection*>(this);
    else if (iid == IID_IGunHttp)
        interfaceObject = static_cast<IGunHttp*>(this);
    else if (iid == IID_IGunAccount)
        interfaceObject = static_cast<IGunAccount*>(this);
    else if (iid == IID_IGunChat)
        interfaceObject = static_cast<IGunChat*>(this);
    else if (iid == IID_IGunFriends)
        interfaceObject = static_cast<IGunFriends*>(this);
    else if (iid == IID_IGunHost)
        interfaceObject = static_cast<IGunHost*>(this);
    else if (iid == IID_IGunBrowser)
        interfaceObject = static_cast<IGunBrowser*>(this);
    else if (iid == IID_IGunXml)
        interfaceObject = static_cast<IGunXml*>(this);
    else
        return E_NOINTERFACE;
    AddRef();
    *object = interfaceObject;
    return S_OK;
}

// 0x100017c0
ULONG __stdcall CGunConnection::AddRef()
{
    InterlockedIncrement(&m_RefCount);
    return m_RefCount;
}

// 0x100017e0
ULONG __stdcall CGunConnection::Release()
{
    const long count = InterlockedDecrement(&m_RefCount);
    if (count == 0)
        delete this;
    return count;
}

// 0x100019e0
HRESULT __stdcall CGunConnection::CreateQueue()
{
    CGunAllocator* newAllocator = nullptr;
    CGunQueue* newQueue = nullptr;
    HRESULT result = CGunAllocator::Create(&newAllocator);
    if (result >= 0)
    {
        result = CGunQueue::Create(&newQueue, newAllocator);
        if (result >= 0)
        {
            m_Allocator = newAllocator;
            m_EventQueue = newQueue;
            return result;
        }
    }
    if (newAllocator != nullptr)
        GunFree(newAllocator);
    if (newQueue != nullptr)
        GunFree(newQueue);
    return result;
}

// 0x10001a70
HRESULT __stdcall CGunConnection::InitCom()
{
    GunComInit* const newComInit = static_cast<GunComInit*>(GunAlloc(sizeof(GunComInit)));
    if (newComInit == nullptr)
        return E_OUTOFMEMORY;
    GunComInitConstruct(newComInit);
    const HRESULT result = GunComInitStart(newComInit);
    if (result >= 0)
    {
        m_ComInit = newComInit;
    }
    else
    {
        GunComInitDestroy(newComInit);
        GunFree(newComInit);
    }
    return result;
}

// 0x10002880. AppGuidIn is not checked. A failure after the queue or the COM init object was
// made leaves them in place (a further call makes new ones).
long __stdcall CGunConnection::Initialize(GUID* appGUIDIn, const wchar_t* gameVersionIn, unsigned long localeIn,
                                          const wchar_t* keyNameIn)
{
    wchar_t* guidText = nullptr;
    if (m_Initialized)
        return GUN_E_ALREADYINITIALIZED;
    if (gameVersionIn == nullptr || keyNameIn == nullptr)
        return E_INVALIDARG;
    HRESULT result = CreateQueue();
    if (result >= 0)
        result = InitCom();
    if (result >= 0)
        result = GunGUIDToWideAlloc(appGUIDIn, &guidText);
    if (result >= 0)
    {
        wchar_t* const versionCopy = GunStrDupW(gameVersionIn);
        wchar_t* const keyNameCopy = versionCopy != nullptr ? GunStrDupW(keyNameIn) : nullptr;
        if (keyNameCopy != nullptr)
        {
            m_Initialized = 1;
            m_AppGUID = *appGUIDIn;
            m_GameVersion = versionCopy;
            m_KeyName = keyNameCopy;
            m_AppGUIDText = guidText;
            m_Locale = localeIn;
            return result;
        }
        result = E_OUTOFMEMORY;
        GunFree(versionCopy);
    }
    GunFree(guidText);
    return result;
}

// 0x10002980. A live sink is disconnected first, through the interface (0x100029c6), before Host
// is checked; the end of that old connection is handled by the next DispatchQueue and sets status
// 3 with a DisconnectEv while the new connection is under way (0x10006ee0 uses the sink only to
// decide whether to delete it). The new sink is kept at +0x3c also when the transport could not
// be created (0x10002a80); a connect that fails later is reported by the transport as an event.
long __stdcall CGunConnection::Connect(const char* host, unsigned short port)
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    if (m_Sink != nullptr)
        Disconnect();
    if (host == nullptr)
        return E_INVALIDARG;
    CNetSink* const newSink = new (std::nothrow) CNetSink(m_EventQueue);
    HRESULT result;
    if (newSink == nullptr)
    {
        result = E_OUTOFMEMORY;
        m_Status = IGunConnection::STATUS_FAILED;
        m_LastError = result;
    }
    else
    {
        result = CNetClientGlue::Create(m_ComInit, host, port, m_AppGUID, newSink);
        if (result < 0)
        {
            m_Status = IGunConnection::STATUS_FAILED;
            m_LastError = result;
        }
        else
        {
            m_Status = IGunConnection::STATUS_CONNECTING;
            result = E_PENDING;
        }
    }
    m_Sink = newSink;
    return result;
}

// 0x10002aa0. The transport is closed at once (m_DirectPlay's Close, then the drain): every message
// still kept and then its end ({2, sink, 0xC112040D}) are posted to the event queue and reach the
// next DispatchQueue, where the end sets status 3 again and posts a DisconnectEv. Those items
// carry the sink's address, and the transport events are matched to the current sink by address
// (0x10006f62), so the sink is not deleted here.
// The host session (+0x90) stays; the copy last sent (+0x94) is freed, so the next m_HostData
// reports every item as new. The crypto context and the session key stay.
long __stdcall CGunConnection::Disconnect()
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    if (m_Sink == nullptr)
        return GUN_E_CLOSED;
    m_Sink->Close();
    // Close has freed the glue and the client. Their end event normally clears these pointers;
    // when it could not be queued the sink would keep them, and its destructor frees Field_0x04.
    m_Sink->Field_0x04 = nullptr;
    m_Sink->m_Endpoint = nullptr;
    m_Sink->Field_0x0c = nullptr;
    // The closed sink gets a release event behind its last event; OnTransportEvent deletes it
    // there. The original does not free the sink.
    PostSinkRelease(m_EventQueue, m_Sink);
    m_Sink = nullptr;
    FreeLastSentHostData();
    m_Status = IGunConnection::STATUS_DISCONNECTED;
    return S_OK;
}

// 0x10002af0
long __stdcall CGunConnection::GetStatus(ConnectStatus* statusOut)
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    if (statusOut == nullptr)
        return E_INVALIDARG;
    *statusOut = m_Status;
    return S_OK;
}

// 0x10002b20
long __stdcall CGunConnection::GetLastError()
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    return m_Status == IGunConnection::STATUS_FAILED ? m_LastError : S_OK;
}

// 0x10002b50. The sink's Pump result is not used. Pop returns S_OK after each item handled,
// S_FALSE when the handler failed and E_PENDING when the queue is empty; the loop stops at the
// first result other than S_OK.
long __stdcall CGunConnection::DispatchQueue(Gun2::IGUNQueueRead* readerIn)
{
    if (!m_Initialized)
    {
        m_Reader = nullptr;
        return GUN_E_NOTINITIALIZED;
    }
    m_Reader = readerIn;
    if (m_Sink != nullptr)
        m_Sink->Pump();
    HRESULT result;
    do
    {
        result = m_EventQueue->Pop(static_cast<CGunQueueHandler*>(this));
    } while (result == S_OK);
    if (result == E_PENDING)
        result = S_OK;
    m_Reader = nullptr;
    return result;
}

// 0x10006e90
HRESULT __stdcall CGunConnection::OnQueueItem(Gun2::GUNQueueMessage* item)
{
    switch (item->kind)
    {
    case 0:
        return OnTransportEvent(reinterpret_cast<const GunTransportEvent*>(item->body));
    case 1:
        return OnMessage(item);
    case 2:
        return OnHostDataFlush();
    default:
        return S_OK;
    }
}

// 0x100073d0. ConnectRes and ConInfoRes are acted on in any status, also when no handshake runs
// (a repeated ConnectRes repeats the key exchange and sends ConInfo again; a ConInfoRes without
// a ConnectRes gives status 2). HostDataRes is dropped whatever its HR.
HRESULT __stdcall CGunConnection::OnMessage(Gun2::GUNQueueMessage* item)
{
    CGunMessage* const message = reinterpret_cast<CGunMessage*>(item->body);
    HRESULT result = S_OK;
    switch (message->m_Type)
    {
    case GUN_TYPE_CONNECT_RES:
        result = OnConnectRes(static_cast<CGunConnectResMsg*>(message));
        break;
    case GUN_TYPE_CON_INFO_RES:
        result = OnConInfoRes(static_cast<CGunConInfoResMsg*>(message));
        break;
    case GUN_TYPE_HOST_DATA_RES:
        break;
    default:
        if (m_Reader != nullptr)
            result = m_Reader->Read(item);
        break;
    }
    delete message;
    return result;
}

// 0x10007450
HRESULT __stdcall CGunConnection::OnHostDataFlush()
{
    m_FlushPosted = 0;
    if (m_HostDataDirty)
        SendHostData();
    return S_OK;
}

namespace
{
    // Port-only helper: the queue item that hands a message to the reader, {4, 1, 0, 0, message},
    // which the original builds inline (0x10006f90, 0x1000735c); flag 4 makes the queue keep the
    // pointer.
    Gun2::GUNQueueMessage MessageItem(CGunMessage* message)
    {
        Gun2::GUNQueueMessage item;
        item.Field_0x00 = 4;
        item.kind = 1;
        item.Field_0x08 = 0;
        item.size = 0;
        item.body = reinterpret_cast<Gun2::GUNMessage*>(message);
        return item;
    }
}

// 0x10001970
HRESULT __stdcall CGunConnection::SendGunMessage(CGunMessage* message)
{
    char* bytes = nullptr;
    unsigned long length = 0;
    HRESULT result = GunSerializeMessage(message, &bytes, &length);
    if (result >= 0)
        result = m_Sink->Send(bytes, length);
    if (bytes != nullptr)
        GunFree(bytes);
    return result;
}

// 0x10001b10. The buffer is on the stack, 4 bytes per character and 12 more (_alloca, rounded up
// to 4 by the original): always enough for the UTF-8 text, which RC4 does not lengthen. The
// original keeps the length in one variable (the Text argument's slot) that Encrypt overwrites,
// so an encryption that fails with last error 0 - a success - sends the plain text.
HRESULT __stdcall CGunConnection::EncryptString(GunBlob** blob, const wchar_t* text)
{
    GunBlob* newBlob = nullptr;
    const int size = (int)wcslen(text) * 4 + 0xc;
    BYTE* const buffer = static_cast<BYTE*>(_alloca((size + 3) & ~3));
    HRESULT result;
    if (buffer == nullptr)
    {
        result = E_OUTOFMEMORY;
    }
    else
    {
        // The length lives in the Text argument's slot (0x10001b4b): when the conversion fails
        // without a last error, which counts as success, the slot still holds the text pointer
        // and Encrypt is given that value as the length.
        int length = (int)reinterpret_cast<uintptr_t>(text);
        result = GunWideToUTF8(text, reinterpret_cast<char*>(buffer), size, &length);
        if (result >= 0)
        {
            if (m_SessionKey == nullptr)
            {
                result = GUN_E_NOTCONNECTED;
            }
            else
            {
                DWORD written = (DWORD)length;
                result = m_SessionKey->Encrypt(buffer, written, (DWORD)size, &written);
                if (result >= 0)
                {
                    result = GunCreateBlob(&newBlob, written, buffer);
                    if (result >= 0)
                    {
                        *blob = newBlob;
                        newBlob = nullptr;
                    }
                }
            }
        }
    }
    GunFree(newBlob);
    return result;
}

// 0x10006ee0. The Cx of Connect is the object's own address. The local event message is null
// when memory runs out; the original calls its Init all the same (0x10006f59, 0x10006fe8).
// Results of the event's Init and of the post are not used.
HRESULT __stdcall CGunConnection::OnTransportEvent(const GunTransportEvent* event)
{
    CGunConnectMsg request;
    CNetSinkBase* const eventSink = event->sink;
    switch (event->kind)
    {
    case GUN_TRANSPORT_CONNECTED:
    {
        HRESULT result = request.Init((unsigned long)reinterpret_cast<uintptr_t>(this), g_GunProtocolVersion);
        if (result < 0)
            return result;
        result = SendGunMessage(&request);
        if (result < 0)
            return result;
        break;
    }
    case GUN_TRANSPORT_CONNECT_FAILED:
    {
        CGunConnectFailedEvMsg* const failed = new (std::nothrow) CGunConnectFailedEvMsg;
        failed->Init(0);
        if (m_Sink != nullptr && eventSink == m_Sink)
        {
            delete eventSink;
            m_Sink = nullptr;
        }
        const Gun2::GUNQueueMessage item = MessageItem(failed);
        m_EventQueue->Post(&item);
        m_LastError = event->result;
        m_Status = IGunConnection::STATUS_FAILED;
        break;
    }
    case GUN_TRANSPORT_DISCONNECTED:
    {
        CGunDisconnectEvMsg* const disconnected = new (std::nothrow) CGunDisconnectEvMsg;
        disconnected->Init(0);
        if (m_Sink != nullptr && eventSink == m_Sink)
        {
            delete eventSink;
            m_Sink = nullptr;
        }
        const Gun2::GUNQueueMessage item = MessageItem(disconnected);
        m_EventQueue->Post(&item);
        m_Status = IGunConnection::STATUS_DISCONNECTED;
        break;
    }
    case GUN_TRANSPORT_SINK_RELEASED:
        // A sink closed by Disconnect: every event it posted has been handled, nothing refers to
        // it any more. The original does not free it.
        delete eventSink;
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
//   7. ConInfo {Cx of the ConnectRes, Locale, CdKey = the encrypted name, m_AppGUID text,
//      Random = the SIMPLEBLOB} sent.
// On a failure after step 4 the new session key is destroyed and +0x6c cleared (0x1000716f).
HRESULT __stdcall CGunConnection::OnConnectRes(CGunConnectResMsg* message)
{
    CGunConInfoMsg reply;
    DWORD clientRandom = 0;
    GunBlob* wrappedKey = nullptr;
    GunBlob* cdKey = nullptr;
    CryptKey* newKey = nullptr;
    HRESULT result;
    if (!message->m_Ready)
    {
        result = GUN_E_NOTINITIALIZED;
        goto Done;
    }
    {
        result = message->m_HR;
        const unsigned long cx = message->m_Cx;
        const DWORD serverRandom = (DWORD)message->m_Random;
        const GunBlob* const serverKey = message->m_RsaKey;
        if (result < 0)
        {
            m_Status = IGunConnection::STATUS_FAILED;
            m_LastError = result;
            goto Done;
        }
        if (m_CryptContext == nullptr)
        {
            m_CryptContext = new (std::nothrow) CryptContext;
            if (m_CryptContext == nullptr)
            {
                result = E_OUTOFMEMORY;
                goto failed;
            }
            result = m_CryptContext->SetContainer(g_GunCryptContainerName, true);
            if (result < 0)
                goto failed;
        }
        result = m_CryptContext->ImportPublicKey(serverKey);
        if (result < 0)
            goto failed;
        result = m_CryptContext->GenRandom(sizeof(clientRandom), reinterpret_cast<BYTE*>(&clientRandom));
        if (result < 0)
            goto failed;
        result = m_CryptContext->DeriveSessionKey(&newKey, clientRandom, serverRandom);
        if (result < 0)
            goto failed;
        // The original keeps the session key of an earlier ConnectRes at +0x6c until it is
        // overwritten (0x10007249) or cleared (0x1000716f) below, and never destroys it: every
        // further key exchange of the object (a reconnect, or a server repeating ConnectRes) leaks
        // one key. The port destroys it here.
        if (m_SessionKey != nullptr)
        {
            delete m_SessionKey;
            m_SessionKey = nullptr;
        }
        result = newKey->ExportSimpleBlob(&wrappedKey);
        if (result < 0)
            goto failed;
        m_SessionKey = newKey;
        result = EncryptString(&cdKey, m_KeyName);
        if (result < 0)
            goto failed;
        result = reply.Init(cx, (int)m_Locale, cdKey, m_AppGUIDText, wrappedKey);
        if (result < 0)
            goto failed;
        result = SendGunMessage(&reply);
        if (result < 0)
            goto failed;
        newKey = nullptr;
        goto Done;
    }
failed:
    if (newKey != nullptr)
    {
        m_SessionKey = nullptr;
        delete newKey;
    }
Done:
    GunFree(wrappedKey);
    GunFree(cdKey);
    return result;
}

// 0x100072b0
HRESULT __stdcall CGunConnection::OnConInfoRes(CGunConInfoResMsg* message)
{
    if (!message->m_Ready)
        return GUN_E_NOTINITIALIZED;
    HRESULT result = message->m_HR;
    const int time = message->m_Time;
    if (result < 0)
    {
        m_Status = IGunConnection::STATUS_FAILED;
        m_LastError = result;
        return result;
    }
    CGunConnectEvMsg* const connected = new (std::nothrow) CGunConnectEvMsg;
    connected->Init(0, time);
    const Gun2::GUNQueueMessage item = MessageItem(connected);
    result = m_EventQueue->Post(&item);
    if (result < 0)
    {
        m_Status = IGunConnection::STATUS_FAILED;
    }
    else
    {
        m_Status = IGunConnection::STATUS_CONNECTED;
        if (m_SessionItems != nullptr)
            ScheduleHostDataFlush();
    }
    return result;
}
