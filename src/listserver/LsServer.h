// The list server's protocol: the connections and their handshake, the host entries made from
// HostData, and the server list handed out with Page / PageRes (docs/re/list_server_protocol.md).
// Runs on the main thread only; DirectPlay's threads reach it through the transport's events.
//
// Port-only: the original game has no list server program.

#pragma once

#include "LsCrypto.h"
#include "LsIdentity.h"
#include "LsSettings.h"
#include "LsTransport.h"
#include "LsXml.h"

#include <map>
#include <string>
#include <vector>

enum ConnectionState
{
    CONNECTION_NEW,             // waiting for Connect
    CONNECTION_KEY_EXCHANGE,    // ConnectRes sent, waiting for ConInfo
    CONNECTION_READY,           // ConInfoRes sent: HostData and Page are served
    CONNECTION_NOT_SERVED,      // the key exchange failed; closed at the handshake deadline
    CONNECTION_CLOSING,         // removed; waiting for DirectPlay's end of the player
};

struct ClientConnection
{
    DPNID player;
    unsigned long number;       // running number in the log
    std::string address;
    ConnectionState state;
    DWORD created;              // GetTickCount at the connect
    DWORD lastActivity;         // the last message served
    unsigned long long entry;   // serial of its host entry; 0 for none

    // The rate limits: counts since windowStart.
    DWORD windowStart;
    unsigned long windowMessages;
    unsigned long windowPages;
    bool noticeLogged;          // a refusal was logged in this window

    // The pass over the list that pages 0, 1, 2, ... make.
    bool inPass;
    long nextPage;              // the PageNo that continues it
    unsigned long long cursor;  // serial of the last row sent
    unsigned long rowsSent;

    unsigned long unknown;      // messages of a type the server does not serve
    unsigned long malformed;    // messages that are not a well-formed text of a served type
    unsigned long outOfOrder;   // served types in the wrong state
    std::string closeReason;
};

class CListServer
{
public:
    CListServer(const ServerSettings& settings, CTransport* transport, const CKeyExchange* keys);

    void HandleEvent(const TransportEvent& event);
    // Once a second: the handshake and idle deadlines, the end of identity holds.
    void Tick();
    // The totals of the run, for the log at the end.
    void LogTotals() const;

private:
    void HandleConnected(const TransportEvent& event);
    void HandleReceived(ClientConnection& connection, const std::string& data);
    void HandleGone(const TransportEvent& event);
    void HandleConnect(ClientConnection& connection, const XMLMessage& document);
    void HandleConInfo(ClientConnection& connection, const XMLMessage& document);
    void HandleHostData(ClientConnection& connection, const XMLMessage& document);
    void HandlePage(ClientConnection& connection, const XMLMessage& document);

    bool ReadSessionItem(const XMLMessage& document, int list, bool* found, std::vector<HostProperty>* properties, const char** why) const;
    void AppendRow(std::string* out, const HostEntry& entry) const;
    void Notice(ClientConnection& connection, const char* format, ...);
    void Close(ClientConnection& connection, const char* reason);
    void RemoveEntry(ClientConnection& connection, const char* why);

    const ServerSettings& m_Settings;
    CTransport* m_Transport;
    const CKeyExchange* m_Keys;
    std::map<DPNID, ClientConnection> m_Connections;
    std::map<unsigned long long, HostEntry> m_Entries;     // in registration order
    std::map<std::string, unsigned long> m_AddressEntries;
    CIdentityTable m_Identities{m_Settings, &m_Entries};
    unsigned long long m_NextSerial = 1;
    unsigned long m_NextNumber = 1;

    // Totals of the run.
    unsigned long m_Accepted = 0;
    unsigned long m_Registered = 0;
    unsigned long m_HostDataRefused = 0;
    unsigned long m_Pages = 0;
    unsigned long m_Unknown = 0;
    unsigned long m_Malformed = 0;
    unsigned long m_OutOfOrder = 0;
};
