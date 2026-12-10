// The rpclocal RPC transport foundation: the packet routing, the packet-type registry and the
// connection queues that carry packets between freelancer.exe and Server.dll (implemented in
// Transport.cpp).
//
// Retail: rpclocal.dll.

#pragma once

#include <windows.h>
#include <cstdio>
#include <deque>
#include <iosfwd>
#include <map>
#include <string>

class CDAPacket;
class IClient;
class IChatClient;

// CRPCRefObject, CDAPacket, PacketFactoryFn, the factory / registry return codes,
// PacketTypeInfo and CPacketFactory are shared with remoteserver.dll (its
// IServerImpl allocates packets the same way) and live in src/include/RPC/Packet.h.
#include "RPC/Packet.h"

// See docs/re/rpclocal.md. rpclocal.dll is a bidirectional proxy, not a wrapper:
//   * freelancer.exe asks it for IServer  -> IServerImpl serializes each call into a
//     CDAPacket (channel 1 or 3) and pushes it through PushToServer;
//   * Server.dll asks it for IClient      -> the IClient proxy serializes each call into a
//     CDAPacket (channel 1 or 2) and hands it to its packet send.
// IServerImpl::Update drains the client-bound queue and RPCHandleIncomingPacket
// re-dispatches each packet into the real IClient inside freelancer.exe (g_RealClient) or
// the chat client (g_RealChatClient).
//
// Routing header: CDAPacket's PacketID.
//   Channel = header >> 16 ; Opcode = header & 0xfff ; the payload starts at packet+0x20.

// Builds one MSVCP60 std::list embedded in a packet, as eight constructors do inline (e.g.
// CHARACTERINFO's): allocator byte, operator new(8 + sizeof(T)) sentinel linked to itself,
// size 0, head = sentinel. CREATESHIP and CREATESOLAR reach the same result through
// COMMON.DLL's std::list<CollisionGroupDesc>::list and DamageList::DamageList. Nothing is
// tested. The allocator byte is stored as 0: retail copies an uninitialised stack byte that
// nothing reads.
// listHeader is the packet's list member (an MSVCP60 std::list header).
void RPCPacketBuildListSentinel(void* listHeader, unsigned int nodeSize);

// Tears down one list built by RPCPacketBuildListSentinel, as every retail packet
// destructor does (e.g. CREATELOOT's): unlink and free each node, then the
// sentinel; head = 0, size = 0. Node values are not touched; a destructor that owns them
// frees them first.
void RPCPacketDestroyEmbeddedList(void* listHeader);

// ===========================================================================
// RPCMarshalStream -- the cursor the packet codec slots run on.
//
// The state is not a separate object: it is CDAPacket's four marshal fields
// (MarshalCursor = 0, MarshalLimit = capacity, MarshalPtr = buffer, MarshalError = 0),
// set up by Encode or Decode and addressed off the packet by the codec. In the original
// every field of a codec follows one idiom:
//     MarshalCursor += width;
//     if (MarshalCursor > MarshalLimit) MarshalError = errorCode;  // equal is fine
//     if (MarshalError) return errorCode;
//     <write *MarshalPtr / read *MarshalPtr>; MarshalPtr += width;
// Here only CDAPacket's own Encode and Decode use it; they write the header and nothing
// else.
// ===========================================================================
class RPCMarshalStream {
public:
    // Mirrors the codec prologue. inBuffer/inCapacity are the codec's own two arguments.
    RPCMarshalStream(CDAPacket& inPacket, void* inBuffer, unsigned int inCapacity);

    // Bytes emitted or consumed so far -- what the codec reports back through its
    // out-parameter.
    unsigned int Length() const { return m_Packet.MarshalCursor; }

    // The two header bytes written without a bounds check, cursor set to 2 and the sticky
    // error cleared. The original's header writer (and its copy inlined in Encode) contains
    // no compare at all: it ignores the limit, writes unconditionally and returns 0, so every
    // original encoder's `if (result) return 0x16` is unreachable. The call sites, not
    // the callee, store that zero into the sticky error. Every header write is the first
    // write on its stream, so "set cursor to 2" equals "advance by 2".
    //
    // Reproduced on purpose: with a capacity below 2, retail writes the two routing bytes
    // past the end of the buffer and reports success (docs/re/packet_format_quirks.md).
    void PutHeaderUnchecked(unsigned short value);

private:
    // No state beyond the packet's own four dwords, as in retail.
    CDAPacket& m_Packet;
};

// The two bytes every encoder of the original puts first:
//     header = (word)(packetID & 0xfff) | (((packetID >> 16) & 0xff) << 8)
// A plain OR of two overlapping ranges, not a bitfield pack: bits 8..11 come from both the
// opcode and the channel byte.
unsigned short RPCPacketHeaderWord(unsigned int packetID);

// ===========================================================================
// PacketWireStats -- the per-packet-type byte counters Encode and Decode feed.
//
// Field names come from the original's own CSV header, written by DumpPacketStats.
//
// The records live in g_RPCPacketStats, a std::map<unsigned int, PacketWireStats> reached
// through RPCFindWireStats (operator[]: an unseen id gets a zeroed record).
//
// ExecTimeTotal / ExecTimeAvg are never written by rpclocal.dll (the codec tails touch
// only the integer counters); they are carried so the CSV keeps the original's columns,
// and stay zero.
struct PacketWireStats {
    unsigned int OutCount;        // bumped by every encoder tail
    unsigned int InCount;         // bumped by every decoder tail
    unsigned int OutAvgSize;      // OutTotalBytes / OutCount, integer division
    unsigned int InAvgSize;       // InTotalBytes / InCount
    unsigned int OutMaxSize;
    unsigned int InMaxSize;
    unsigned int OutTotalBytes;
    unsigned int InTotalBytes;
    double ExecTimeTotal;         // never written inside this module
    double ExecTimeAvg;           // never written inside this module
};

// The tail every encoder and decoder of the original runs:
//   * the encoder accounts the cursor as it stands (its length includes the header);
//   * the decoder adds 2 to the total, to the max before the compare and to the new max,
//     because its length excludes the header the dispatcher consumed;
//   * the max compare is strict, so an equal length does not rewrite the max.
// The average is recomputed after each packet as an unsigned integer division, truncating.
void RPCRecordEncodedPacket(unsigned int packetID, unsigned int length);
void RPCRecordDecodedPacket(unsigned int packetID, unsigned int length);

// The record for packetID, inserted zeroed when missing.
PacketWireStats* RPCFindWireStats(unsigned int packetID);
extern std::map<unsigned int, PacketWireStats> g_RPCPacketStats;


// Builds the CREATESHIP / CREATESOLAR hardpoint-name dictionary. The packet factory's
// construction calls it last, as in the original. Defined in WireCreateObject.cpp.
void RPCBuildHardpointDictionary();


// The packet factory singleton. Returns the cached object when there is one (use count not
// incremented), otherwise builds and publishes a new one (null included). As in the
// original, nothing ever clears the cache, so after IServerImpl::Shutdown releases the
// object the cache dangles; harmless because freelancer.exe FreeLibrary()s the module right
// after Shutdown (ShutdownServerConnection and FreeServerModule in
// src/Freelancer/Client/Network/ServerConnect.cpp).
// Callers: IServerImpl::Startup and the IClient proxy's Startup (each keeps it as its packet
// factory), and IServerImpl::DumpPacketStats / the IClient proxy's stats dump.
CPacketFactory* RPCGetPacketFactory();

// The three registrators (PacketRegistry.cpp), 162 entries in total. Each returns 4 when
// packetFactory is null, 0 otherwise.
int RPCRegisterCommonPackets(CPacketFactory* packetFactory);
int RPCRegisterServerPackets(CPacketFactory* packetFactory);
int RPCRegisterClientPackets(CPacketFactory* packetFactory);

// ===========================================================================
// PacketQueue / RPCConnection -- the connection and its four packet queues.
//
// Four queues in two read/write pairs. Each push tries the write queue first, then the read
// queue; each pop reads the read queue. The server-bound pair is drained by the client pump,
// the client-bound pair by IServerImpl::Update. Start allocates the two read queues for
// MODE_SINGLE_BUFFERED and all four for MODE_DOUBLE_BUFFERED. IServerImpl::Connect passes
// MODE_SINGLE_BUFFERED, so the write queues stay null and both directions push into the
// queue they pop from.
//
// Each queue is a std::deque<CDAPacket*> with one leading byte (the Start() mode). The
// pointer is copied into the deque block, so CDAPacket's Field_0x08 is never touched by the
// queue.
//
// The original's push and pop take no lock, and neither do these. The original has a
// CRITICAL_SECTION behind the started flag, initialised on Start's success path and deleted
// in the destructor (also when Start never ran); nothing enters it, and the module does not
// import EnterCriticalSection. The port leaves the section out.
// ===========================================================================
class PacketQueue {
public:
    explicit PacketQueue(unsigned char inMode);

    void Push(CDAPacket* packet);     // retail deque::push_back
    CDAPacket* Pop();                 // retail front() + pop_front()
    void DestroyAll();                  // one arm of the RPCConnection destructor

private:
    unsigned char m_Mode;
    std::deque<CDAPacket*> m_Packets;
};

class RPCConnection {
public:
    // Start() return codes.
    enum StartResult {
        START_OK            = 0,
        START_BAD_MODE       = 1,
        START_ALLOC_FAILED   = 2,
        START_ALREADY_ON     = 3
    };
    // The two mode bits Start() tests.
    enum StartMode {
        MODE_SINGLE_BUFFERED = 1,    // two queues; what IServerImpl::Connect passes
        MODE_DOUBLE_BUFFERED = 2     // four queues, separate read and write sides
    };
    // The push functions return PUSH_NO_QUEUE when the target queue pointer is null.
    enum PushResult {
        PUSH_OK             = 0,
        PUSH_NO_QUEUE        = 4
    };

    RPCConnection();
    ~RPCConnection();                  // `delete` adds the free after it

    unsigned int Start(unsigned int inMode);

    unsigned int PushServerBound(CDAPacket* packet);
    CDAPacket* PopServerBound();
    unsigned int PushClientBound(CDAPacket* packet);
    CDAPacket* PopClientBound();

private:
    void DestroyQueue(PacketQueue* queue);             // one arm of the destructor

    PacketQueue* m_ServerBoundRead;
    PacketQueue* m_ServerBoundWrite;     // null in mode 1
    PacketQueue* m_ClientBoundRead;
    PacketQueue* m_ClientBoundWrite;     // null in mode 1
    unsigned int  m_Mode;
    bool          m_Started;
};

// ===========================================================================
// Module-wide transport state
// ===========================================================================
// The CDAConnection. The original keeps three pointers to the same singleton:
//   RPCCreateConnection's own cache          -> g_RPCConnection (here)
//   the server-side pointer (IServerImpl)    -> g_ServerConnection (IServerImpl.cpp)
//   the client-side pointer (IClient proxy)  -> g_ClientConnection (LocalClientProxy.cpp)
// As in the original: IServerImpl::Shutdown frees the object and clears only
// g_ServerConnection, so a second Connect in the same load would get the freed pointer back.
// freelancer.exe never does that: it FreeLibrary()s the module right after Shutdown
// (ShutdownServerConnection, FreeServerModule; src/Freelancer/Client/Network/ServerConnect.cpp).
extern RPCConnection* g_RPCConnection;
// The packet-type registry is not a module global: IServerImpl and the IClient proxy each
// hold it as a member, filled from RPCGetPacketFactory().
// The real client interfaces inside freelancer.exe.
extern IClient* g_RealClient;
extern IChatClient* g_RealChatClient;
// The caller's module path, saved by IServerImpl::Startup.
extern char g_CallerModulePath[260];
// The "connected" flag: set by IServerImpl::Connect once the connection started, cleared by
// DisConnect, Shutdown and the IClient proxy's DisconnectClient, read by the pump
// (RPCClientPump). Defined in LocalClientProxy.cpp.
extern bool g_RPCConnected;

// Returns the singleton, creating it on first call. It does not start it --
// IServerImpl::Connect starts it with Start(MODE_SINGLE_BUFFERED); the client pump only
// fetches it. A packet pushed before Connect is dropped by PushToServer or the IClient
// proxy's packet send, as in the original.
RPCConnection* RPCCreateConnection();

// ===========================================================================
// Incoming dispatch -- the original's IServerImpl::HandlePacket
// ===========================================================================
// Returns true when the packet was routed into a real IClient / IChatClient method.
bool RPCHandleIncomingPacket(CDAPacket* packet);

// ===========================================================================
// The IClient proxy rpclocal exports.
// ===========================================================================
IClient* RPCGetClientProxy();
IChatClient* RPCGetChatClientProxy();
// The IClient proxy's Update: the client-side pump IServerImpl::Update runs.
void RPCClientPump();

