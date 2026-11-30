// The DirectPlay 8 network classes of DALib.dll (CDPClient, CDPServer, CDPMsgList, CGunWrapper,
// ...), the transport that RemoteClient.dll and remoteserver.dll are built on.
//
// Members defined in the header are exported from DALib and from each module that retail exports
// its own copies from (freelancer.exe, RemoteClient.dll, remoteserver.dll); static accessors are
// kept out of line. Only DALIB_API is needed from dalib_core.h, so FLServer.exe's MFC code can
// include this header without the DirectX 8 render headers.
//
// Retail: DALib.dll.

#pragma once

// Only DALIB_API (and CriticalWarningFn for the DALib bodies) is needed here; DALib.h would
// drag the DirectX 8 render headers into FLServer.exe's MFC code (see dalib_core.h).
#include "dalib_core.h"

#include <windows.h>

// Self-contained minimal DirectPlay8 COM definitions (no legacy DX8 SDK required).
#include "dplay8_min.h"

// gundll.dll's interfaces, used by CGunWrapper.
#include "gun_api.h"

#include <list>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// Retail stamps module-local copies of the header-defined members (implicit copy ctor/operator=,
// inline virtuals, vftable) into each module that subclasses these classes, and exports them
// (dumpbin -exports EXE\*): freelancer.exe IDPMsgHandler, CDPMsgList, CDPClient, CDPServer,
// CGunWrapper; RemoteClient.dll IDPMsgHandler, CDPMsgList, CDPClientProxy, CDPServer;
// remoteserver.dll IDPMsgHandler, CDPMsgList, CDPClient. Out-of-line members are still DALib's,
// reached through DALib.lib's import thunks -- so a module that exports one of these classes must
// not touch its static data members directly (an import library has no thunk for data).
#if defined(DALIB_EXPORTS) || defined(FREELANCER_EXPORTS)
#define DALIB_NET_API __declspec(dllexport)
#else
#define DALIB_NET_API __declspec(dllimport)
#endif

#if defined(DALIB_EXPORTS) || defined(FREELANCER_EXPORTS) || defined(REMOTECLIENT_EXPORTS) || \
    defined(REMOTESERVER_EXPORTS)
#define DALIB_NET_BASE_API __declspec(dllexport)
#else
#define DALIB_NET_BASE_API __declspec(dllimport)
#endif

#if defined(DALIB_EXPORTS) || defined(FREELANCER_EXPORTS) || defined(REMOTESERVER_EXPORTS)
#define DALIB_NET_CLIENT_API __declspec(dllexport)
#else
#define DALIB_NET_CLIENT_API __declspec(dllimport)
#endif

#if defined(DALIB_EXPORTS) || defined(FREELANCER_EXPORTS) || defined(REMOTECLIENT_EXPORTS)
#define DALIB_NET_SERVER_API __declspec(dllexport)
#else
#define DALIB_NET_SERVER_API __declspec(dllimport)
#endif

#if defined(DALIB_EXPORTS) || defined(REMOTECLIENT_EXPORTS)
#define DALIB_NET_PROXY_API __declspec(dllexport)
#else
#define DALIB_NET_PROXY_API __declspec(dllimport)
#endif

// C4251: the std:: members of the exported classes below need no dll-interface -- every module
// that touches them compiles them from this header with the same STL.
// C4275: CGunWrapper's base Gun2::IGUNQueueRead is not exported, as in retail (no export names it).
#pragma warning(push)
#pragma warning(disable : 4251 4275)

class CDPMessage;
class CDPClientProxy;
class CDPServer;

// Four callback slots; this base has no virtual destructor.
class DALIB_NET_BASE_API IDPMsgHandler
{
public:
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the default ctor, copy ctor and this.
    IDPMsgHandler& operator=(IDPMsgHandler const&) = default;

    virtual void OnReceive(unsigned char* Data, unsigned long Size)
    {
        (void)Data;
        (void)Size;
    }
    virtual void OnConnect(long Result)
    {
        (void)Result;
    }
    virtual void OnDisconnect()
    {
    }
    virtual void OnAddHost(_DPNMSG_ENUM_HOSTS_RESPONSE* Response)
    {
        (void)Response;
    }
};

// Queue payload; copying preserves borrowed/owned pointers and event-specific words.
class DALIB_API CDPMessage
{
public:
    CDPMessage() = default;
    virtual ~CDPMessage() = default;

    // .text:065c3240: MOV EAX,[ECX+0x8]; RET.
    unsigned char* const GetData()
    {
        return Data;
    }
    // .text:065c3250: MOV EAX,[ECX+0xc]; RET (ICF-shared with CGunWrapper::GetConnection).
    const unsigned long GetSize()
    {
        return Size;
    }

    unsigned long Type = 0;         // +0x04 -- 0 receive, 1 connect complete, 3 terminated, 4 enum response
    unsigned char* Data = nullptr;  // +0x08
    unsigned long Size = 0;         // +0x0c
    DPNHANDLE ReceiveBufferHandle = 0; // +0x10 -- returned to DirectPlay after dispatch
    unsigned long SenderId = 0;     // +0x14 -- DPNID of the sender; ExtractMsgs filters on this
    void* Owner = nullptr;          // +0x18 -- owning CDPClient / CDPClientProxy
    HRESULT ConnectResult = 0;      // +0x1c -- connect-complete result
};

static_assert(sizeof(DPNHANDLE) == 4 && sizeof(HRESULT) == 4, "DirectPlay message words");
static_assert(sizeof(CDPMessage) == 0x20, "CDPMessage footprint");
static_assert(offsetof(CDPMessage, ReceiveBufferHandle) == 0x10, "receive-buffer handle");
static_assert(offsetof(CDPMessage, ConnectResult) == 0x1c, "connect result");

// Synchronized message queue with a manual-reset nonempty event.
class DALIB_NET_BASE_API CDPMsgList
{
public:
    CDPMsgList();
    virtual ~CDPMsgList();

    void Lock();
    void Unlock();
    void Add(CDPMessage* Message);
    CDPMessage* GetNextMsg();
    CDPMessage* PeekNextMsg();
    // Moves every queued message whose SenderId == Id from this list into Dest.
    void ExtractMsgs(unsigned long Id, CDPMsgList& Dest);
    // Moves every message from Other into this list, then clears Other and resets its event.
    void CopyList(CDPMsgList& Other);
    void WaitForMsg(unsigned long TimeoutMs);
    void SetEmptyEvent();

private:
    std::list<CDPMessage*> Messages;
    CRITICAL_SECTION Cs;
    HANDLE EmptyEvent = nullptr;
};

// Callback base plus virtual destructor; game subclasses provide event handlers.
class DALIB_NET_CLIENT_API CDPClient : public IDPMsgHandler
{
public:
    CDPClient();
    virtual ~CDPClient();

    IDirectPlay8Client* GetClient();

    void Cleanup();
    // Password: the session password (null or empty for none), kept with the host until the
    // attempt is made.
    bool AddConnectAttempt(const wchar_t* Host, wchar_t* Password);
    bool ProcessConnectAttempt();
    void Close();
    void CancelEnums();
    bool Send(unsigned char* Data, unsigned long Size);
    void SetGUID(GUID& ApplicationGuid);
    bool EnumerateHosts();
    // Argument order from .text:065c2b49-2b61 (EnumHosts dwEnumCount/dwRetryInterval/dwTimeOut =
    // params 3/4/5); freelancer.exe .text:005ac69f passes (host, port, 2, 0, 0).
    bool EnumerateHost(const wchar_t* HostAddress, unsigned long Port, unsigned long EnumCount,
                       unsigned long RetryInterval, unsigned long TimeOut);

    // .text:065c2eb0: MOV EAX,[ECX+0x7c]; RET. Inline: retail freelancer.exe exports its own
    // copy (.text:0041c1b0).
    long GetConnectResult()
    {
        return ConnectResult;
    }

    // Process queued messages. Must be called on the game thread; HandleClientMsg (DirectPlay8
    // IO thread callback) only queues into IncomingMsgs.
    void DispatchMsgs(unsigned long TimeoutMs);

    static unsigned long GetLastMsgTimestamp();
    static unsigned long GetPingDelay();
    static unsigned long GetSendQueueSize();
    static bool IsPingOutstanding();
    static void SetSourcePort(unsigned long Port);
    static unsigned long GetLinkQuality();

protected:
    // Password null: none; otherwise it is sent and DPNSESSION_REQUIREPASSWORD is set.
    bool ConnectToServer(const wchar_t* Host, const wchar_t* Password);

    static long __stdcall HandleClientMsg(void* UserContext, unsigned long MessageId, void* MsgData);

    static unsigned long m_dwLastMsgReceivedTime; // .data:065ca120
    static unsigned long m_dwPingSendTime;        // .data:065ca1ac
    static unsigned long m_dwPingReceiveTime;     // .data:065ca1b0
    static unsigned long m_dwPingSendCount;       // .data:065ca1b4
    static unsigned long m_dwPingReceiveCount;    // .data:065ca1b8
    static unsigned long m_dwPingLastTime;        // .data:065ca1bc
    static unsigned long m_dwRoundTripTime;       // .data:065ca1c0
    static unsigned long m_dwSourcePort;          // .data:065ca1c4
    static unsigned long m_dwLinkQuality;         // .data:065ca020

private:
    IDirectPlay8Client* Client = nullptr;    // +0x04
    bool bConnected = false;                 // +0x08
    unsigned long Reserved0xC = 0;           // +0x0c -- set by ctor, never read within DALib.dll

    CDPMsgList IncomingMsgs;                 // +0x10 -- fed by HandleClientMsg (IO thread)
    CDPMsgList WorkingMsgs;                  // +0x3c -- DispatchMsgs's own working copy

    GUID ApplicationGuid{};                  // +0x68..+0x74

protected:
    // +0x78: the handle of the host enumeration (EnumerateHosts); read by client subclasses
    // (CLoginMgr::PingServers), cleared when the operation completes. Keep declaration order.
    DPNHANDLE EnumHostsHandle = 0;

private:
    long ConnectResult = 0;                  // +0x7c

    std::list<std::pair<std::wstring, std::wstring>> PendingConnectAttempts; // +0x80
    bool bCoInitialized = false;             // +0x8c
};

// Server-side client proxy; game subclasses provide event handlers.
class DALIB_NET_PROXY_API CDPClientProxy : public IDPMsgHandler
{
public:
    CDPClientProxy();
    virtual ~CDPClientProxy();

    bool SendMsgs();
    bool Send(void* Data, unsigned long Size);
    bool Disconnect();
    bool GetConnectionStats(_DPN_CONNECTION_INFO* Info);
    double GetLinkSaturation();
    void UpdateQueueHistory();
    unsigned int GetSendQSize();
    unsigned int GetSendQBytes();
    // DPN_MSGID_SEND_COMPLETE hook (CDPServer::HandleDPServerMsg .text:065c48e9); retail body
    // is the empty `RET 4` at .text:065c3af0.
    void OnMsgSent(unsigned long SendTime);

    CDPServer* Owner = nullptr;       // +0x04
    unsigned long PlayerId = 0;       // +0x08
    bool bConnected = true;           // +0x60

private:
    friend class CDPServer;

    DWORD LastActivityTime = 0;       // +0x0c
    CDPMsgList SendQueue;             // +0x10
    int QueuedBytes = 0;              // +0x3c
    int QueuedCount = 0;              // +0x40
    unsigned long QueueHistory[3] = {1000, 1000, 1000}; // +0x44,+0x48,+0x4c
    DWORD LastHistoryUpdateTime = 0;  // +0x50
    double LinkSaturation = 0.0;      // +0x58
};

// Server owns a proxy-creation hook and has no IDPMsgHandler base.
class DALIB_NET_SERVER_API CDPServer
{
public:
    CDPServer();
    virtual ~CDPServer();
    // Factory hook: a derived server supplies its own CDPClientProxy subclass.
    virtual CDPClientProxy* CreateClientProxy();

    void SetGUID(GUID& Guid);
    void SetSessionName(const wchar_t* Name);
    void SetMaxPlayers(int MaxPlayers);
    void SetPassword(const wchar_t* Password);
    bool SetEnumResponse(void* Data, unsigned long Size);

    bool BeginHosting(unsigned int Port);
    void StopHosting();

    bool SendTo(CDPClientProxy* Proxy, void* Data, unsigned long Size);
    void DisconnectClient(unsigned long PlayerId);
    bool GetConnectionStats(CDPClientProxy* Proxy, _DPN_CONNECTION_INFO* Info);
    bool GetConnectionStats(_DPN_CONNECTION_INFO* Info);
    unsigned int GetSendQSize(CDPClientProxy* Proxy);
    unsigned int GetSendQBytes(CDPClientProxy* Proxy);
    void GetPort(std::vector<unsigned long>& Ports);

    void DispatchMsgs();

    static unsigned long GetLastMsgTimestamp();
    static void CrashCleanup();

protected:
    static long __stdcall HandleDPServerMsg(void* UserContext, unsigned long MessageId, void* MsgData);

    void GetHostAddresses();
    void ReleaseHostAddresses();
    void UpdateDescription();

    static unsigned long m_dwLastMsgReceivedTime; // .data:065ca254
    static CDPServer* m_pServer;                  // .data:065ca284

private:
    IDirectPlay8Server* Server = nullptr; // +0x04
    DPN_APPLICATION_DESC AppDesc{};       // +0x08 (pwszSessionName / pwszPassword point below)
    wchar_t SessionName[260]{};           // +0x50
    wchar_t Password[260]{};              // +0x258

    IDirectPlay8Address* HostAddresses[64]{}; // +0x460
    DWORD NumHostAddresses = 0;               // +0x560

    bool bHosting = false;         // +0x564
    unsigned long OwnPlayerId = 0; // +0x568

    CDPMsgList IncomingMsgs;       // +0x56c

    unsigned char EnumResponseData[0x400]{}; // +0x598
    unsigned long EnumResponseSize = 0;      // +0x998
};

// GUN queue reader and COM-reference lifetime owner.
class DALIB_NET_API CGunWrapper : public Gun2::IGUNQueueRead
{
public:
    CGunWrapper(const char* DllPath, GUID& Guid, const char* ServerName, unsigned long Port,
                wchar_t* CdKey);
    virtual long __stdcall Read(Gun2::GUNQueueMessage* Message) override;
    virtual ~CGunWrapper();

    IGunConnection::ConnectStatus GetStatus();
    void Update();
    static void Shutdown();

    // .text:065c3250 (ICF-shared with CDPMessage::GetSize): MOV EAX,[ECX+0xc]; RET. Inline:
    // retail freelancer.exe exports its own (.text:004148a0).
    IGunConnection* GetConnection()
    {
        return Connection;
    }
    // .text:065c5c20 / exe .text:0041be70.
    IGunHost* GetHost()
    {
        return Host;
    }
    // .text:065c5c30 / exe .text:00415070.
    IGunBrowser* GetBrowser()
    {
        return Browser;
    }
    // .text:065c5c40 / exe .text:0041be80: hand this object to the connection as the reader.
    void DispatchQueue()
    {
        if (Connection != nullptr)
        {
            Connection->DispatchQueue(this);
        }
    }

private:
    HMODULE Module;                         // +0x04 -- LoadLibraryA(DllPath)
    unsigned char Field_0x08;               // +0x08 zeroed by ctor (065c5840) and dtor, copied by copy ctor /
                                            // operator=, never read
    IGunConnection* Connection;             // +0x0c
    IGunHost* Host;                         // +0x10
    IGunBrowser* Browser;                   // +0x14
    IGunConnection::ConnectStatus Status;   // +0x18
    char* ServerName;                       // +0x1c -- _strdup(ServerName)
    unsigned long Port;                     // +0x20
    unsigned long RetryTime;                // +0x24 -- timeGetTime() deadline for the next reconnect
};

#pragma warning(pop)
