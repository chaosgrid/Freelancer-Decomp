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

// Only DALIB_API (and g_CriticalWarningFn for the DALib bodies) is needed here; DALib.h would
// drag the DirectX 8 render headers into FLServer.exe's MFC code (see dalib_core.h).
#include "Core.h"

#include <windows.h>

// Self-contained minimal DirectPlay8 COM definitions (no legacy DX8 SDK required).
#include "SDK/DPlay8Min.h"

// gundll.dll's interfaces, used by CGunWrapper.
#include "GunDll/GunDll.h"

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

    virtual void OnReceive(unsigned char* data, unsigned long size)
    {
        (void)data;
        (void)size;
    }
    virtual void OnConnect(long result)
    {
        (void)result;
    }
    virtual void OnDisconnect()
    {
    }
    virtual void OnAddHost(_DPNMSG_ENUM_HOSTS_RESPONSE* response)
    {
        (void)response;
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
        return m_Data;
    }
    // .text:065c3250: MOV EAX,[ECX+0xc]; RET (ICF-shared with CGunWrapper::GetConnection).
    const unsigned long GetSize()
    {
        return m_Size;
    }

    unsigned long m_Type = 0;         // +0x04 -- 0 receive, 1 connect complete, 3 terminated, 4 enum response
    unsigned char* m_Data = nullptr;  // +0x08
    unsigned long m_Size = 0;         // +0x0c
    DPNHANDLE m_ReceiveBufferHandle = 0; // +0x10 -- returned to DirectPlay after dispatch
    unsigned long m_SenderID = 0;     // +0x14 -- DPNID of the sender; ExtractMsgs filters on this
    void* m_Owner = nullptr;          // +0x18 -- owning CDPClient / CDPClientProxy
    HRESULT m_ConnectResult = 0;      // +0x1c -- connect-complete result
};

static_assert(sizeof(DPNHANDLE) == 4 && sizeof(HRESULT) == 4, "DirectPlay message words");
static_assert(sizeof(CDPMessage) == 0x20, "CDPMessage footprint");
static_assert(offsetof(CDPMessage, m_ReceiveBufferHandle) == 0x10, "receive-buffer handle");
static_assert(offsetof(CDPMessage, m_ConnectResult) == 0x1c, "connect result");

// Synchronized message queue with a manual-reset nonempty event.
class DALIB_NET_BASE_API CDPMsgList
{
public:
    CDPMsgList();
    virtual ~CDPMsgList();

    void Lock();
    void Unlock();
    void Add(CDPMessage* message);
    CDPMessage* GetNextMsg();
    CDPMessage* PeekNextMsg();
    // Moves every queued message whose m_SenderID == id from this list into dest.
    void ExtractMsgs(unsigned long id, CDPMsgList& dest);
    // Moves every message from other into this list, then clears other and resets its event.
    void CopyList(CDPMsgList& other);
    void WaitForMsg(unsigned long timeoutMs);
    void SetEmptyEvent();

private:
    std::list<CDPMessage*> m_Messages;
    CRITICAL_SECTION m_Cs;
    HANDLE m_EmptyEvent = nullptr;
};

// Callback base plus virtual destructor; game subclasses provide event handlers.
class DALIB_NET_CLIENT_API CDPClient : public IDPMsgHandler
{
public:
    CDPClient();
    virtual ~CDPClient();

    IDirectPlay8Client* GetClient();

    void Cleanup();
    // password: the session password (null or empty for none), kept with the host until the
    // attempt is made.
    bool AddConnectAttempt(const wchar_t* host, wchar_t* password);
    bool ProcessConnectAttempt();
    void Close();
    void CancelEnums();
    bool Send(unsigned char* data, unsigned long size);
    void SetGUID(GUID& applicationGUID);
    bool EnumerateHosts();
    // Argument order from .text:065c2b49-2b61 (EnumHosts dwEnumCount/dwRetryInterval/dwTimeOut =
    // params 3/4/5); freelancer.exe .text:005ac69f passes (host, port, 2, 0, 0).
    bool EnumerateHost(const wchar_t* hostAddress, unsigned long port, unsigned long enumCount,
                       unsigned long retryInterval, unsigned long timeOut);

    // .text:065c2eb0: MOV EAX,[ECX+0x7c]; RET. Inline: retail freelancer.exe exports its own
    // copy (.text:0041c1b0).
    long GetConnectResult()
    {
        return m_ConnectResult;
    }

    // Process queued messages. Must be called on the game thread; HandleClientMsg (DirectPlay8
    // IO thread callback) only queues into m_IncomingMsgs.
    void DispatchMsgs(unsigned long timeoutMs);

    static unsigned long GetLastMsgTimestamp();
    static unsigned long GetPingDelay();
    static unsigned long GetSendQueueSize();
    static bool IsPingOutstanding();
    static void SetSourcePort(unsigned long port);
    static unsigned long GetLinkQuality();

protected:
    // password null: none; otherwise it is sent and DPNSESSION_REQUIREPASSWORD is set.
    bool ConnectToServer(const wchar_t* host, const wchar_t* password);

    static long __stdcall HandleClientMsg(void* userContext, unsigned long messageID, void* msgData);

    static unsigned long s_LastMsgReceivedTime; // .data:065ca120; retail: m_dwLastMsgReceivedTime
    static unsigned long s_PingSendTime;        // .data:065ca1ac; retail: m_dwPingSendTime
    static unsigned long s_PingReceiveTime;     // .data:065ca1b0; retail: m_dwPingReceiveTime
    static unsigned long s_PingSendCount;       // .data:065ca1b4; retail: m_dwPingSendCount
    static unsigned long s_PingReceiveCount;    // .data:065ca1b8; retail: m_dwPingReceiveCount
    static unsigned long s_PingLastTime;        // .data:065ca1bc; retail: m_dwPingLastTime
    static unsigned long s_RoundTripTime;       // .data:065ca1c0; retail: m_dwRoundTripTime
    static unsigned long s_SourcePort;          // .data:065ca1c4; retail: m_dwSourcePort
    static unsigned long s_LinkQuality;         // .data:065ca020; retail: m_dwLinkQuality

private:
    IDirectPlay8Client* m_Client = nullptr;    // +0x04
    bool m_Connected = false;                 // +0x08
    unsigned long Reserved0xC = 0;           // +0x0c -- set by ctor, never read within DALib.dll

    CDPMsgList m_IncomingMsgs;                 // +0x10 -- fed by HandleClientMsg (IO thread)
    CDPMsgList m_WorkingMsgs;                  // +0x3c -- DispatchMsgs's own working copy

    GUID m_ApplicationGUID{};                  // +0x68..+0x74

protected:
    // +0x78: the handle of the host enumeration (EnumerateHosts); read by client subclasses
    // (CLoginMgr::PingServers), cleared when the operation completes. Keep declaration order.
    DPNHANDLE m_EnumHostsHandle = 0;

private:
    long m_ConnectResult = 0;                  // +0x7c

    std::list<std::pair<std::wstring, std::wstring>> m_PendingConnectAttempts; // +0x80
    bool m_CoInitialized = false;             // +0x8c
};

// Server-side client proxy; game subclasses provide event handlers.
class DALIB_NET_PROXY_API CDPClientProxy : public IDPMsgHandler
{
public:
    CDPClientProxy();
    virtual ~CDPClientProxy();

    bool SendMsgs();
    bool Send(void* data, unsigned long size);
    bool Disconnect();
    bool GetConnectionStats(_DPN_CONNECTION_INFO* info);
    double GetLinkSaturation();
    void UpdateQueueHistory();
    unsigned int GetSendQSize();
    unsigned int GetSendQBytes();
    // DPN_MSGID_SEND_COMPLETE hook (CDPServer::HandleDPServerMsg .text:065c48e9); retail body
    // is the empty `RET 4` at .text:065c3af0.
    void OnMsgSent(unsigned long sendTime);

    CDPServer* m_Owner = nullptr;       // +0x04
    unsigned long m_PlayerID = 0;       // +0x08
    bool m_Connected = true;           // +0x60

private:
    friend class CDPServer;

    DWORD m_LastActivityTime = 0;       // +0x0c
    CDPMsgList m_SendQueue;             // +0x10
    int m_QueuedBytes = 0;              // +0x3c
    int m_QueuedCount = 0;              // +0x40
    unsigned long m_QueueHistory[3] = {1000, 1000, 1000}; // +0x44,+0x48,+0x4c
    DWORD m_LastHistoryUpdateTime = 0;  // +0x50
    double m_LinkSaturation = 0.0;      // +0x58
};

// Server owns a proxy-creation hook and has no IDPMsgHandler base.
class DALIB_NET_SERVER_API CDPServer
{
public:
    CDPServer();
    virtual ~CDPServer();
    // Factory hook: a derived server supplies its own CDPClientProxy subclass.
    virtual CDPClientProxy* CreateClientProxy();

    void SetGUID(GUID& guid);
    void SetSessionName(const wchar_t* name);
    void SetMaxPlayers(int maxPlayers);
    void SetPassword(const wchar_t* password);
    bool SetEnumResponse(void* data, unsigned long size);

    bool BeginHosting(unsigned int port);
    void StopHosting();

    bool SendTo(CDPClientProxy* proxy, void* data, unsigned long size);
    void DisconnectClient(unsigned long playerID);
    bool GetConnectionStats(CDPClientProxy* proxy, _DPN_CONNECTION_INFO* info);
    bool GetConnectionStats(_DPN_CONNECTION_INFO* info);
    unsigned int GetSendQSize(CDPClientProxy* proxy);
    unsigned int GetSendQBytes(CDPClientProxy* proxy);
    void GetPort(std::vector<unsigned long>& ports);

    void DispatchMsgs();

    static unsigned long GetLastMsgTimestamp();
    static void CrashCleanup();

protected:
    static long __stdcall HandleDPServerMsg(void* userContext, unsigned long messageID, void* msgData);

    void GetHostAddresses();
    void ReleaseHostAddresses();
    void UpdateDescription();

    static unsigned long s_LastMsgReceivedTime; // .data:065ca254; retail: m_dwLastMsgReceivedTime
    static CDPServer* s_Server;                  // .data:065ca284; retail: m_pServer

private:
    IDirectPlay8Server* m_Server = nullptr; // +0x04
    DPN_APPLICATION_DESC m_AppDesc{};       // +0x08 (pwszSessionName / pwszPassword point below)
    wchar_t m_SessionName[260]{};           // +0x50
    wchar_t m_Password[260]{};              // +0x258

    IDirectPlay8Address* m_HostAddresses[64]{}; // +0x460
    DWORD m_NumHostAddresses = 0;               // +0x560

    bool m_Hosting = false;         // +0x564
    unsigned long m_OwnPlayerID = 0; // +0x568

    CDPMsgList m_IncomingMsgs;       // +0x56c

    unsigned char m_EnumResponseData[0x400]{}; // +0x598
    unsigned long m_EnumResponseSize = 0;      // +0x998
};

// GUN queue reader and COM-reference lifetime owner.
class DALIB_NET_API CGunWrapper : public Gun2::IGUNQueueRead
{
public:
    CGunWrapper(const char* dllPath, GUID& guid, const char* serverName, unsigned long port,
                wchar_t* cdKey);
    virtual long __stdcall Read(Gun2::GUNQueueMessage* message) override;
    virtual ~CGunWrapper();

    IGunConnection::ConnectStatus GetStatus();
    void Update();
    static void Shutdown();

    // .text:065c3250 (ICF-shared with CDPMessage::GetSize): MOV EAX,[ECX+0xc]; RET. Inline:
    // retail freelancer.exe exports its own (.text:004148a0).
    IGunConnection* GetConnection()
    {
        return m_Connection;
    }
    // .text:065c5c20 / exe .text:0041be70.
    IGunHost* GetHost()
    {
        return m_Host;
    }
    // .text:065c5c30 / exe .text:00415070.
    IGunBrowser* GetBrowser()
    {
        return m_Browser;
    }
    // .text:065c5c40 / exe .text:0041be80: hand this object to the connection as the reader.
    void DispatchQueue()
    {
        if (m_Connection != nullptr)
        {
            m_Connection->DispatchQueue(this);
        }
    }

private:
    HMODULE m_Module;                         // +0x04 -- LoadLibraryA(dllPath)
    unsigned char Field_0x08;               // +0x08 zeroed by ctor (065c5840) and dtor, copied by copy ctor /
                                            // operator=, never read
    IGunConnection* m_Connection;             // +0x0c
    IGunHost* m_Host;                         // +0x10
    IGunBrowser* m_Browser;                   // +0x14
    IGunConnection::ConnectStatus m_Status;   // +0x18
    char* m_ServerName;                       // +0x1c -- _strdup(serverName)
    unsigned long m_Port;                     // +0x20
    unsigned long m_RetryTime;                // +0x24 -- timeGetTime() deadline for the next reconnect
};

#pragma warning(pop)
