// The DirectPlay 8 network classes of DALib.dll (CDPClient, CDPServer, CDPMsgList, CGunWrapper,
// ...), the transport that RemoteClient.dll and remoteserver.dll are built on.
//
// Members defined in the header are exported from DALib and from each module that retail exports
// its own copies from (freelancer.exe, RemoteClient.dll, remoteserver.dll); static accessors are
// kept out of line. Only DALIB_API is needed from Core.h, so FLServer.exe's MFC code can
// include this header without the DirectX 8 render headers.
//
// Retail: DALib.dll.

#pragma once

// Only DALIB_API (and g_CriticalWarningFn for the DALib bodies) is needed here; DALib.h would
// drag the DirectX 8 render headers into FLServer.exe's MFC code (see Core.h).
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
// inline virtuals, vftable) into each module that subclasses these classes, and exports them:
// freelancer.exe IDPMsgHandler, CDPMsgList, CDPClient, CDPServer,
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

// Four callbacks; this base has no virtual destructor.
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

    unsigned char* const GetData()
    {
        return Data;
    }
    const unsigned long GetSize()
    {
        return Size;
    }

    unsigned long Type = 0;         // 0 receive, 1 connect complete, 3 terminated, 4 enum response
    unsigned char* Data = nullptr;
    unsigned long Size = 0;
    DPNHANDLE ReceiveBufferHandle = 0; // returned to DirectPlay after dispatch
    unsigned long SenderID = 0;     // DPNID of the sender; ExtractMsgs filters on this
    void* Owner = nullptr;          // owning CDPClient / CDPClientProxy
    HRESULT ConnectResult = 0;      // connect-complete result
};

static_assert(sizeof(DPNHANDLE) == 4 && sizeof(HRESULT) == 4, "DirectPlay message words");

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
    // Moves every queued message whose senderID == id from this list into dest.
    void ExtractMsgs(unsigned long id, CDPMsgList& dest);
    // Moves every message from other into this list, then clears other and resets its event.
    void MoveList(CDPMsgList& other);  // retail: CopyList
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
    // enumCount, retryInterval and timeOut go to IDirectPlay8Client::EnumHosts as dwEnumCount,
    // dwRetryInterval and dwTimeOut; freelancer.exe passes (host, port, 2, 0, 0).
    bool EnumerateHost(const wchar_t* hostAddress, unsigned long port, unsigned long enumCount,
                       unsigned long retryInterval, unsigned long timeOut);

    // Inline: freelancer.exe exports its own copy.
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

    static unsigned long s_LastMsgReceivedTime; // retail: m_dwLastMsgReceivedTime
    static unsigned long s_PingSendTime;        // retail: m_dwPingSendTime
    static unsigned long s_PingReceiveTime;     // retail: m_dwPingReceiveTime
    static unsigned long s_PingSendCount;       // retail: m_dwPingSendCount
    static unsigned long s_PingReceiveCount;    // retail: m_dwPingReceiveCount
    static unsigned long s_PingLastTime;        // retail: m_dwPingLastTime
    static unsigned long s_RoundTripTime;       // retail: m_dwRoundTripTime
    static unsigned long s_SourcePort;          // retail: m_dwSourcePort
    static unsigned long s_LinkQuality;         // retail: m_dwLinkQuality

private:
    IDirectPlay8Client* m_Client = nullptr;
    bool m_Connected = false;
    unsigned long Reserved0xC = 0;           // set by the constructor, never read within DALib.dll

    CDPMsgList m_IncomingMsgs;                 // fed by HandleClientMsg (IO thread)
    CDPMsgList m_WorkingMsgs;                  // DispatchMsgs's own working copy

    GUID m_ApplicationGUID{};

protected:
    // The handle of the host enumeration (EnumerateHosts); read by client subclasses
    // (CLoginMgr::PingServers), cleared when the operation completes. Keep declaration order.
    DPNHANDLE m_EnumHostsHandle = 0;

private:
    long m_ConnectResult = 0;

    std::list<std::pair<std::wstring, std::wstring>> m_PendingConnectAttempts;
    bool m_CoInitialized = false;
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
    // DPN_MSGID_SEND_COMPLETE hook, called from CDPServer::HandleDPServerMsg; the original body
    // is empty.
    void OnMsgSent(unsigned long sendTime);

private:
    CDPServer* m_Owner = nullptr;
    unsigned long m_PlayerID = 0;
    bool m_Connected = true;

    friend class CDPServer;

    DWORD m_LastActivityTime = 0;
    CDPMsgList m_SendQueue;
    int m_QueuedBytes = 0;
    int m_QueuedCount = 0;
    unsigned long m_QueueHistory[3] = {1000, 1000, 1000};
    DWORD m_LastHistoryUpdateTime = 0;
    double m_LinkSaturation = 0.0;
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

    static unsigned long s_LastMsgReceivedTime; // retail: m_dwLastMsgReceivedTime
    static CDPServer* s_Server;                  // retail: m_pServer

private:
    IDirectPlay8Server* m_Server = nullptr;
    DPN_APPLICATION_DESC m_AppDesc{};       // pwszSessionName / pwszPassword point below
    wchar_t m_SessionName[260]{};
    wchar_t m_Password[260]{};

    IDirectPlay8Address* m_HostAddresses[64]{};
    DWORD m_NumHostAddresses = 0;

    bool m_Hosting = false;
    unsigned long m_OwnPlayerID = 0;

    CDPMsgList m_IncomingMsgs;

    unsigned char m_EnumResponseData[0x400]{};
    unsigned long m_EnumResponseSize = 0;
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

    // Inline: freelancer.exe exports its own copies of these four.
    IGunConnection* GetConnection()
    {
        return m_Connection;
    }
    IGunHost* GetHost()
    {
        return m_Host;
    }
    IGunBrowser* GetBrowser()
    {
        return m_Browser;
    }
    // Hand this object to the connection as the reader.
    void DispatchQueue()
    {
        if (m_Connection != nullptr)
        {
            m_Connection->DispatchQueue(this);
        }
    }

private:
    HMODULE m_Module;                         // LoadLibraryA(dllPath)
    // Zeroed by the constructor and destructor, copied by the copy constructor and operator=,
    // never read.
    unsigned char Field_0x08;
    IGunConnection* m_Connection;
    IGunHost* m_Host;
    IGunBrowser* m_Browser;
    IGunConnection::ConnectStatus m_Status;
    char* m_ServerName;                       // _strdup(serverName)
    unsigned long m_Port;
    unsigned long m_RetryTime;                // timeGetTime() deadline for the next reconnect
};

#pragma warning(pop)
