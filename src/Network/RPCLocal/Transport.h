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

// See docs/re/rpclocal.md. Retail rpclocal.dll is a bidirectional proxy, not a wrapper:
//   * freelancer.exe asks it for IServer  -> IServerImpl serializes each call into a
//     CDAPacket (channel 1 or 3) and pushes it through PushToServer (vtable +0x170);
//   * Server.dll asks it for IClient      -> the .data:Client object serializes each
//     call into a CDAPacket (channel 1 or 2) and hands it to IClient slot 9 (+0x24).
// IServerImpl::Update drains the client-bound queue and IServerImpl::HandlePacket
// (0x06d81170) re-dispatches each packet into the real IClient inside freelancer.exe
// (.data:0x06dbbcd8) or the chat client (.data:0x06dbbcd4).
//
// Routing header: the dword at CDAPacket+0x0c.
//   Channel = header >> 16 ; Opcode = header & 0xfff ; payload starts at +0x20.

// Builds one MSVCP60 std::list embedded in a packet, as eight constructors do inline (e.g.
// CHARACTERINFO's): allocator byte, operator new(8 + sizeof(T)) sentinel linked to itself,
// size 0, head = sentinel. CREATESHIP and CREATESOLAR reach the same result through
// COMMON.DLL's std::list<CollisionGroupDesc>::list and DamageList::DamageList. Nothing is
// tested. The allocator byte is stored as 0: retail copies an uninitialised stack byte that
// nothing reads.
// listHeader is the packet's list member (a retail 0x0c std::list header).
void RPCPacketBuildListSentinel(void* listHeader, unsigned int nodeSize);

// Tears down one list built by RPCPacketBuildListSentinel, as every retail packet
// destructor does (e.g. CREATELOOT's FUN_06d9d1f0): unlink and free each node, then the
// sentinel; head = 0, size = 0. Node values are not touched; a destructor that owns them
// frees them first.
void RPCPacketDestroyEmbeddedList(void* listHeader);

// ===========================================================================
// RPCMarshalStream -- the cursor the packet codec slots run on.
//
// Modelled on the CREATESHIP/CREATESOLAR codec pair (encoder FUN_06da3720, decoder
// FUN_06da4020, driven from the Encode/Decode slots 0x06d97d20 / 0x06d98250 and 0x06dac7c0 /
// 0x06daca80).
//
// The state is not a separate object: it is the four dwords at packet+0x10..+0x1c
// (m_MarshalCursor = 0, m_MarshalLimit = capacity, m_MarshalPtr = buffer, m_MarshalError = 0),
// set up by the slot, addressed off `this` (CDAPacket) by the codec. Every field follows one idiom:
//     m_MarshalCursor += width;
//     if (m_MarshalCursor > m_MarshalLimit) m_MarshalError = errorCode;  // == is OK (JBE)
//     if (m_MarshalError) return errorCode;
//     <write *m_MarshalPtr / read *m_MarshalPtr>; m_MarshalPtr += width;
// The cursor is checked before the access, and once m_MarshalError is set every later field
// short-circuits, so a codec never partially writes past the end.
//
// Error codes are per direction and double as the codec's return value: 0x16 encode, 0x17
// decode.
// ===========================================================================
class RPCMarshalStream {
public:
    // Retail's two direction codes, used both as the sticky error and as the value the
    // codec returns to its caller.
    static const unsigned int ENCODE_OVERFLOW = 0x16;
    static const unsigned int DECODE_OVERRUN = 0x17;

    // The quantizer constants from .rdata. Encode multiplies by the scale; decode multiplies
    // by a separate precomputed reciprocal rather than dividing.
    //   DAT_06db3fd8 = 00 00 00 00 00 c0 5f 40 = 127.0
    //   DAT_06db3fe0 = 08 04 02 81 40 20 80 3f = 0.007874015748031496
    //   DAT_06db60f0 = 00 00 00 00 00 e0 6f 40 = 255.0
    //   DAT_06db60f8 = 10 10 10 10 10 10 70 3f = 0.00392156862745098
    static const double ORIENTATION_SCALE;      // 127.0
    static const double ORIENTATION_INV_SCALE;   // 1/127
    static const double PERCENT_SCALE;          // 255.0
    static const double PERCENT_INV_SCALE;       // 1/255
    // A third tier (ch2 0x4f SENDCOMM): two multiplies before the ftol, the float 0.1f
    // (DAT_06db6554, cd cc cc 3d) then 255.0, so the field covers [0,10] in 255 steps. The
    // decoder uses a single constant, DAT_06db6558 = 14 14 14 14 14 14 a4 3f = 1/25.5 --
    // ten times PERCENT_INV_SCALE and a different .rdata slot, so not interchangeable.
    static const double TENTH_SCALE;            // 0.1f widened to double
    static const double TENTH_INV_SCALE;         // 1/25.5

    // Mirrors the slot prologue. inBuffer/inCapacity are the codec's own two arguments.
    RPCMarshalStream(CDAPacket& inPacket, void* inBuffer, unsigned int inCapacity);

    unsigned int GetError() const { return m_Packet.m_MarshalError; }
    bool Failed() const { return m_Packet.m_MarshalError != 0; }
    // Bytes emitted or consumed so far -- what the slot reports back through its
    // out-parameter.
    unsigned int Length() const { return m_Packet.m_MarshalCursor; }

    // --- encode side, sticky error ENCODE_OVERFLOW ---
    bool PutDword(unsigned int value);
    bool PutWord(unsigned short value);
    bool PutByte(unsigned char value);
    bool PutFloat(float value);
    bool PutBytes(const void* source, unsigned int count);
    // Advances over count bytes without writing them (a hole retail leaves unwritten).
    bool PutGap(unsigned int count);
    // The two header bytes written without a bounds check, cursor set to 2 and the sticky
    // error cleared. Retail's FUN_06da1380 (and its inlined twin LAB_06da13d0) contains no
    // compare at all: it ignores the Limit argument, writes unconditionally and returns 0,
    // so every encoder's `if (result) return 0x16` is unreachable. The call sites, not the
    // callee, store that zero into the sticky error. Every header write is the first write
    // on its stream, so "set cursor to 2" equals "advance by 2".
    //
    // Reproduced on purpose: with a capacity below 2, retail writes the two routing bytes
    // past the end of the buffer and reports success (docs/re/packet_format_quirks.md).
    void PutHeaderUnchecked(unsigned short value);
    // ftol(value * scale) truncated into one byte. ftol truncates toward zero, as a plain
    // cast to long does.
    bool PutQuantized(float value, double scale);
    // The same into two bytes; retail's only user is the middle precision tier of ch1 0x02
    // FIREWEAPON (DAT_06db6120, DAT_06db6118).
    bool PutQuantizedWord(float value, double scale);
    // ftol(value * scale1 * scale2) into one byte. Not folded into one product: x87 at
    // 53-bit precision rounds each FMUL to double, so the chain really is two multiplies.
    // Retail's only user is the SENDCOMM tier described above.
    bool PutQuantizedTwoStage(float value, double scale1, double scale2);

    // --- decode side, sticky error DECODE_OVERRUN ---
    // Out-parameters are references (never null-tested) and are left untouched when the
    // stream has already failed.
    bool GetDword(unsigned int& outValue);
    bool GetWord(unsigned short& outValue);
    bool GetByte(unsigned char& outValue);
    bool GetFloat(float& outValue);
    bool GetBytes(void* dest, unsigned int count);
    // Consumes count bytes without storing them.
    bool GetGap(unsigned int count);

    // The {dword size, that many raw bytes} pair, the only variable-length primitive
    // outside the strings. The encode side is inlined at every retail call site; the
    // decode side is the packet method FUN_06da1620, which allocates the buffer with
    // operator new BEFORE its second bounds check, so the pointer is stored even when the
    // byte run then overruns, and the packet's destructor frees it. Retail passes one pointer
    // to the contiguous {size, buffer} pair; the port passes the two as separate references.
    bool PutSizedBlock(unsigned int size, const void* buffer);
    bool GetSizedBlock(unsigned int& outSize, void*& outBuffer);
    // invScale is the reciprocal constant (ORIENTATION_INV_SCALE / PERCENT_INV_SCALE).
    //
    // The two extensions are not interchangeable (the wrong one silently corrupts one bit
    // per byte). In FUN_06da4020 the orientation quadruple sign-extends, so 127.0 covers
    // [-1,+1]; every 255.0-scaled percentage (hull fraction, equipment status,
    // collision-group health) zero-extends and covers [0,+1].
    bool GetQuantizedSigned(float& outValue, double invScale);
    bool GetQuantizedUnsigned(float& outValue, double invScale);
    // The 16-bit inverse of PutQuantizedWord; retail sign-extends the word. There is no
    // unsigned 16-bit form in retail.
    bool GetQuantizedWordSigned(float& outValue, double invScale);

    // --- the cursor and the buffer pointer, moved separately ---
    //
    // Most codecs move both together. ch1 0x12 PLAYER_TRADE does not: its trailing dword is
    // always written and read, but the cursor bump for it depends on COMMON.DLL::IsMPServer,
    // and the encoder and decoder disagree on which way round (see WireChannel1.cpp).
    //
    // Reserve is the bare advance-and-check; errorCode is a parameter because retail's
    // PLAYER_TRADE decoder stores the encoder's 0x16 at one of its bounds checks
    // (06da7541), reproduced.
    bool Reserve(unsigned int width, unsigned int errorCode);

    // --- the wide-string pair, FUN_06da14f0 / FUN_06da1580 ---
    //
    // A separate primitive from PutSizedBlock's {dword size, bytes}; only ch3 0x39
    // CREATENEWCHAR uses them. Differences from everything else here:
    //  * the count is a word, wcslen without the terminator;
    //  * the bounds test is JC, not JBE, so m_MarshalCursor == m_MarshalLimit is an error
    //    and a string that exactly fills the buffer is rejected;
    //  * a failure does not set the sticky error: retail returns 0x16 / 0x17 straight out
    //    of the helper, so the caller must return on false (Failed() stays false).
    //
    // GetWideString allocates 2*len+2 and NUL-terminates; the caller owns the block. When
    // len is zero it yields null and leaves the buffer pointer un-advanced although the
    // cursor moved by 2 -- a retail asymmetry, reproduced.
    bool PutWideString(const wchar_t* text);
    bool GetWideString(wchar_t*& outText);
    // Store / load four bytes at the buffer pointer and move it on, leaving the cursor
    // alone. Both refuse to touch memory once the stream has failed, as retail's
    // `if (packet+0x1c) return` gate does.
    bool PutDwordUncounted(unsigned int value);
    bool GetDwordUncounted(unsigned int& outValue);

private:
    // The advance-and-check prologue every field shares.
    bool Advance(unsigned int width, unsigned int errorCode);
    // The same, with the JC comparison of the wide-string helpers: reaching the limit
    // exactly is already an error.
    bool AdvanceStrict(unsigned int width, unsigned int errorCode);

    // No state beyond the packet's own four dwords, as in retail.
    CDAPacket& m_Packet;
};

// The two bytes every retail encoder puts first, from FUN_06da1380:
//     header = (word)(*(ushort*)(packet+0x0c) & 0xfff) | (*(uchar*)(packet+0x0e) << 8)
// A plain OR of two overlapping ranges, not a bitfield pack: bits 8..11 come from both the
// opcode and the channel byte.
unsigned short RPCPacketHeaderWord(unsigned int packetID);

// ===========================================================================
// PacketWireStats -- the per-packet-type byte counters every codec feeds.
//
// Field names come from retail's own CSV header (.rdata:06db3e40, written by FUN_06d961b0
// DumpPacketStats); the fprintf argument order fixes the offsets:
//   "%u,%u,%u,%u,%f,%f,"  <- +0x04, +0x14, +0x0c, +0x1c, (double)+0x20, (double)+0x28
//   "%u,%u,%u,%u"         <- +0x00, +0x10, +0x08, +0x18
// The 0x30-byte size matches the zeroed 12-dword temp FUN_06da1730 copies into a new entry.
//
// Retail keeps these in a std::map<unsigned int, PacketWireStats> at .data:06dbbf4c,
// reached through FUN_06da16b0 -> FUN_06da1730 (operator[]: an unseen id gets a zeroed
// record). RPCFindWireStats is that pair; the map is g_RPCPacketStats.
//
// execTimeTotal / execTimeAvg are never written by rpclocal.dll (the codec tails touch
// only the six dwords); they are carried so the CSV keeps retail's columns, and stay zero.
struct PacketWireStats {
    unsigned int outCount;        // +0x00  bumped by every encoder tail
    unsigned int inCount;         // +0x04  bumped by every decoder tail
    unsigned int outAvgSize;      // +0x08  outTotalBytes / outCount, INTEGER division
    unsigned int inAvgSize;       // +0x0c  inTotalBytes / inCount
    unsigned int outMaxSize;      // +0x10
    unsigned int inMaxSize;       // +0x14
    unsigned int outTotalBytes;   // +0x18
    unsigned int inTotalBytes;    // +0x1c
    double execTimeTotal;         // +0x20  never written inside this module
    double execTimeAvg;           // +0x28  never written inside this module
};

// The tail every encoder and decoder runs (e.g. 06da4c48 encode, 06da4edc decode):
//   * the encoder accounts the cursor as it stands (its length includes the header);
//   * the decoder adds 2 to the total, to the max before the compare and to the new max,
//     because its length excludes the header the dispatcher consumed;
//   * the max compare is strict, so an equal length does not rewrite the max.
// The average is recomputed after each packet as an unsigned integer division, truncating.
void RPCRecordEncodedPacket(unsigned int packetID, unsigned int length);
void RPCRecordDecodedPacket(unsigned int packetID, unsigned int length);

// FUN_06da16b0 -> FUN_06da1730: the record for packetID, inserted zeroed when missing.
PacketWireStats* RPCFindWireStats(unsigned int packetID);
// retail .data:06dbbf4c
extern std::map<unsigned int, PacketWireStats> g_RPCPacketStats;


// FUN_06da2820: builds the CREATESHIP / CREATESOLAR hardpoint-name dictionary
// (.data:06dbbf64 map, .data:06dbbf78 count). The packet factory's construction calls it last,
// as in retail. Defined in WireCreateObject.cpp.
void RPCBuildHardpointDictionary();


// FUN_06d95e50: the packet factory singleton over .data:DAT_06dbbe38. Returns the cached object
// when there is one (use count not incremented), otherwise builds and publishes a new one
// (null included). Retail quirk: nothing ever clears DAT_06dbbe38, so after
// IServerImpl::Shutdown releases the object the cache dangles; harmless because
// freelancer.exe FreeLibrary()s the module right after Shutdown (ShutdownServerConnection and
// FreeServerModule in src/Freelancer/Client/Network/ServerConnect.cpp).
// Callers: IServerImpl::Startup and IClient slot 10 (storing it at this+0x08), and
// IServerImpl::DumpPacketStats / IClient slot 125.
CPacketFactory* RPCGetPacketFactory();

// The three retail registrators (PacketRegistry.cpp), 162 entries in total. __cdecl,
// one argument; 4 when it is null, 0 otherwise.
int RPCRegisterCommonPackets(CPacketFactory* packetFactory);   // retail FUN_06d9ace0
int RPCRegisterServerPackets(CPacketFactory* packetFactory);   // retail FUN_06d9bc80
int RPCRegisterClientPackets(CPacketFactory* packetFactory);   // retail FUN_06d9f100

// ===========================================================================
// PacketQueue / CRPCConnection -- the connection and its four packet queues.
//
// The connection is the 0x30-byte object FUN_06d88280 allocates (+0x00..+0x10 and the byte
// at +0x14 zeroed):
//   +0x00  PacketQueue*  server-bound read  queue   (FUN_06d86580 pops from it)
//   +0x04  PacketQueue*  server-bound write queue   (FUN_06d86150 tries it first, then +0x00)
//   +0x08  PacketQueue*  client-bound read  queue   (FUN_06d864a0 pops; IServerImpl::Update)
//   +0x0c  PacketQueue*  client-bound write queue   (FUN_06d85e00 tries it first, then +0x08)
//   +0x10  unsigned int   the Start() mode
//   +0x14  bool           started
//   +0x18  CRITICAL_SECTION (0x18 bytes, completing the 0x30)
//
// Four queues in two read/write pairs. FUN_06d85b60 (Start) allocates +0x00 and +0x08 for
// mode 1, all four for mode 2; returns 3 when already started, 1 for a bad mode, 2 when an
// allocation failed, 0 on success. IServerImpl::Connect passes mode 1, so the write slots
// stay null and both directions push into the queue they pop from.
//
// Each queue is a separate operator_new(0x30) object: a plain MSVC6 std::deque<CDAPacket*>
// with one leading byte (the Start() mode) -- _First at +0x04, _Last +0x14, _Map +0x24,
// _Mapsize +0x28, _Size +0x2c, 0x1000-byte blocks. The pointer is copied into the deque
// block (FUN_06d8cb70), so CDAPacket+0x08 is never touched by the queue.
//
// The port uses std::deque<CDAPacket*>. Retail's push/pop take no lock, and neither do
// ours; the CRITICAL_SECTION is only ever initialised (Start) and deleted (FUN_06d857c0).
// ===========================================================================
class PacketQueue {
public:
    explicit PacketQueue(unsigned char inMode);

    void Push(CDAPacket* packet);     // retail deque::push_back
    CDAPacket* Pop();                 // retail front() + pop_front()
    void DestroyAll();                  // one arm of FUN_06d857c0
    unsigned int Num() const { return (unsigned int)m_Packets.size(); }
    unsigned char GetMode() const { return m_Mode; }

private:
    unsigned char m_Mode;                 // +0x00
    std::deque<CDAPacket*> m_Packets;   // +0x04 .. +0x2f
};

class RPCConnection {
public:
    // FUN_06d85b60 return codes.
    enum StartResult {
        START_OK            = 0,
        START_BAD_MODE       = 1,
        START_ALLOC_FAILED   = 2,
        START_ALREADY_ON     = 3
    };
    // The two mode bits FUN_06d85b60 tests.
    enum StartMode {
        MODE_SINGLE_BUFFERED = 1,    // two queues; what IServerImpl::Connect passes
        MODE_DOUBLE_BUFFERED = 2     // four queues, separate read and write sides
    };
    // FUN_06d85e00 / FUN_06d86150 return 4 when the target queue pointer is null.
    enum PushResult {
        PUSH_OK             = 0,
        PUSH_NO_QUEUE        = 4
    };

    RPCConnection();                   // the stores FUN_06d88280 makes
    ~RPCConnection();                  // retail FUN_06d857c0; `delete` adds the free after it

    unsigned int Start(unsigned int inMode);    // retail FUN_06d85b60
    unsigned int GetMode() const { return m_Mode; }

    unsigned int PushServerBound(CDAPacket* packet);  // retail FUN_06d86150
    CDAPacket* PopServerBound();                      // retail FUN_06d86580
    unsigned int PushClientBound(CDAPacket* packet);  // retail FUN_06d85e00
    CDAPacket* PopClientBound();                      // retail FUN_06d864a0

private:
    void DestroyQueue(PacketQueue* queue);             // one arm of FUN_06d857c0

    PacketQueue* m_ServerBoundRead;      // +0x00
    PacketQueue* m_ServerBoundWrite;     // +0x04  null in mode 1
    PacketQueue* m_ClientBoundRead;      // +0x08
    PacketQueue* m_ClientBoundWrite;     // +0x0c  null in mode 1
    unsigned int  m_Mode;                 // +0x10
    bool          m_Started;             // +0x14
    // +0x18. Initialised only on Start's success path, deleted unconditionally by the
    // destructor, never entered. Retail defect, reproduced: a connection destroyed without
    // a successful Start deletes an uninitialised section (in practice only Shutdown
    // destroys it, after Connect started it).
    CRITICAL_SECTION m_Lock;
};

// ===========================================================================
// Module-wide transport state (retail keeps the same things in .data)
// ===========================================================================
// The CDAConnection. Retail keeps three .data pointers to the same singleton:
//   .data:DAT_06dbbb5c  FUN_06d88280's own cache                -> g_RPCConnection (here)
//   .data:DAT_06dbbd58  the server-side pointer (IServerImpl)   -> g_ServerConnection (IServerImpl.cpp)
//   .data:DAT_06dbbd1c  the client-side pointer (IClient proxy) -> g_ClientConnection
//                                                                  (LocalClientProxy.cpp)
// Retail defect, reproduced: IServerImpl::Shutdown frees the object and clears only
// DAT_06dbbd58, so a second Connect in the same load would get the freed pointer back.
// freelancer.exe never does that: it FreeLibrary()s the module right after Shutdown
// (ShutdownServerConnection, FreeServerModule; src/Freelancer/Client/Network/ServerConnect.cpp).
extern RPCConnection* g_RPCConnection;
// The packet-type registry is not a module global: IServerImpl and the IClient proxy each
// hold it at this+0x08, filled from RPCGetPacketFactory().
// .data:0x06dbbcd8 / 0x06dbbcd4 -- the real client interfaces inside freelancer.exe
extern IClient* g_RealClient;
extern IChatClient* g_RealChatClient;
// .data:0x06dbbbc0 -- the caller's module path, saved by IServerImpl::Startup
extern char g_CallerModulePath[260];
// .data:0x06dbbd19 -- the "connected" byte: set by IServerImpl::Connect once the connection
// started, cleared by DisConnect, Shutdown and IClient slot 17, read by the pump (IClient
// slot 16). Defined in LocalClientProxy.cpp.
extern bool g_RPCConnected;

// FUN_06d88280: return the singleton, creating it on first call. It does not start it --
// IServerImpl::Connect starts it with FUN_06d85b60(conn, 1); IClient slot 16 only fetches
// it. A packet pushed before Connect is dropped by PushToServer or IClient slot 9, as in
// retail.
RPCConnection* RPCCreateConnection();

// ===========================================================================
// Incoming dispatch -- retail IServerImpl::HandlePacket (0x06d81170)
// ===========================================================================
// Returns true when the packet was routed into a real IClient / IChatClient slot.
bool RPCHandleIncomingPacket(CDAPacket* packet);

// ===========================================================================
// The IClient proxy rpclocal exports (retail .data:Client, 0x06dbbcdc).
// ===========================================================================
IClient* RPCGetClientProxy();
IChatClient* RPCGetChatClientProxy();
// IClient slot 16 (0x06d8efc0): the client-side pump IServerImpl::Update runs.
void RPCClientPump();

