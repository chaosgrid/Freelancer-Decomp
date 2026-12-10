// The transport of rpclocal: the refcounted packet base, the packet-type registry and the
// CDAConnection queues. The classes are declared in Transport.h.
//
// Retail: rpclocal.dll.

#include "Transport.h"
#include "Payloads.h"
#include "Containers.h"
#include "Server/IServerTypes.h"
#include "PacketClasses.h"

#include <new>
#include <ostream>
#include <cstring>
#include <cstdio>

// ===========================================================================
// CRPCRefObject -- the refcounted root.
// ===========================================================================

// Only restores the vtable.
// Retail: 0x06d8f4c0
CRPCRefObject::~CRPCRefObject() {
}

// Only the decrement that reaches zero destroys; a count already at zero is
// returned untouched.
// Retail: 0x06d8f4a0
unsigned int CRPCRefObject::Release() {
    if (UsageCount == 0) {
        return UsageCount;
    }
    --UsageCount;
    if (UsageCount != 0) {
        return UsageCount;
    }
    delete this;
    return 0;
}

// ===========================================================================
// CDAPacket -- the original's packet base class, 0x20 bytes.
// ===========================================================================

// The five CDAPacket stores every packet constructor of the original makes: the use count 1
// (CRPCRefObject's), Field_0x08, MarshalCursor and MarshalError zero, PacketID the packet id.
// MarshalLimit and the marshal buffer are left alone.
CDAPacket::CDAPacket(unsigned int inPacketID)
    : Field_0x08(nullptr), PacketID(inPacketID), MarshalCursor(0), MarshalError(0) {
}

// Retail: 0x06da1370
CDAPacket::~CDAPacket() {
}

// The 16-bit wire header, opcode's low 12 bits | channel byte << 8.
unsigned short RPCPacketHeaderWord(unsigned int packetID) {
    const unsigned int opcode = packetID & 0xfff;
    const unsigned int channelByte = (packetID >> 16) & 0xff;
    return (unsigned short)(opcode | (channelByte << 8));
}

// CDAPacket's own Encode: the header and nothing else, and it cannot fail (see
// PutHeaderUnchecked). In the original five of the 162 classes keep it and the others override
// it, and Decode below, with field-by-field codecs. Here every class keeps both:
// local packets pass between client and server by pointer and are never encoded or decoded.
// Retail: 0x06da13d0
unsigned int CDAPacket::Encode(unsigned char** bufferHolder, unsigned int capacity,
                                 unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(PacketID));
    *outLength = stream.Length();                                  // always 2
    RPCRecordEncodedPacket(PacketID, stream.Length());
    return 0;
}

// CDAPacket's own Decode. Consumes nothing.
// Retail: 0x06da1470
unsigned int CDAPacket::Decode(const unsigned char* buffer, unsigned int size,
                                 unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    *outLength = stream.Length();                                  // always 0
    RPCRecordDecodedPacket(PacketID, stream.Length());
    return 0;
}

// The empty body 150 classes keep. Twelve override it.
void CDAPacket::Dump(std::ostream&) const {
}

// The two links every node starts with.
struct RPCEmbeddedListNode {
    RPCEmbeddedListNode* Next;
    RPCEmbeddedListNode* Prev;
};

// The MSVCP60 std::list header, as every embedded list in this module wears it.
// Type-agnostic on purpose: the node size comes from the caller, so one body covers
// node sizes 0x0c, 0x10, 0x14 and 0x50 alike.
struct RPCEmbeddedListHeader {
    unsigned char Allocator;
    RPCEmbeddedListNode* Head;     // the sentinel node
    unsigned int Size;
};

// As in the original's CHARACTERINFO constructor (the other list-building constructors differ
// only in offset and node size). Nothing is tested, not even the operator new result; the
// sentinel's value bytes are left as operator new returned them.
void RPCPacketBuildListSentinel(void* listHeader, unsigned int nodeSize) {
    RPCEmbeddedListHeader* header = static_cast<RPCEmbeddedListHeader*>(listHeader);
    header->Allocator = 0;
    RPCEmbeddedListNode* sentinel =
        static_cast<RPCEmbeddedListNode*>(::operator new(nodeSize));
    sentinel->Next = sentinel;
    sentinel->Prev = sentinel;
    header->Size = 0;
    header->Head = sentinel;
}

// The list half of the original's CREATELOOT destructor: list::erase in a loop, then the
// sentinel.
void RPCPacketDestroyEmbeddedList(void* listHeader) {
    RPCEmbeddedListHeader* header = static_cast<RPCEmbeddedListHeader*>(listHeader);
    RPCEmbeddedListNode* sentinel = header->Head;
    RPCEmbeddedListNode* node = sentinel->Next;
    while (node != sentinel) {
        RPCEmbeddedListNode* erased = node;
        node = node->Next;
        erased->Prev->Next = erased->Next;
        erased->Next->Prev = erased->Prev;
        ::operator delete(erased);
        --header->Size;
    }
    ::operator delete(header->Head);
    header->Head = nullptr;
    header->Size = 0;
}

// ===========================================================================
// RPCMarshalStream -- see the derivation in Transport.h.
// ===========================================================================

RPCMarshalStream::RPCMarshalStream(CDAPacket& inPacket, void* inBuffer,
                                     unsigned int inCapacity)
    : m_Packet(inPacket) {
    m_Packet.MarshalCursor = 0;
    m_Packet.MarshalLimit = inCapacity;
    m_Packet.SetMarshalBuffer(static_cast<unsigned char*>(inBuffer));
    m_Packet.MarshalError = 0;
}

// See the note on the declaration. No bounds check; covers both the header write inlined
// in Encode and the out-of-line one.
// Retail: 0x06da1380
void RPCMarshalStream::PutHeaderUnchecked(unsigned short value) {
    unsigned char* ptr = m_Packet.MarshalBuffer();
    memcpy(ptr, &value, sizeof(value));
    m_Packet.MarshalPtr += 2;
    // Set, not advanced -- the same only because the cursor is 0 at every site.
    m_Packet.MarshalCursor = 2;
    // The original's header writer never touches this field; its callers store its
    // always-zero return value here.
    m_Packet.MarshalError = 0;
}

// ===========================================================================
// CPacketFactory -- the packet-type registry.
// Registration call: RegisterType(channel << 16 | opcode, name, factory).
// ===========================================================================

// The CRPCRefObject base and the empty map, then RPCBuildHardpointDictionary builds the
// hardpoint-name dictionary the original's CREATESHIP / CREATESOLAR equipment codec reads.
// The original inlines this into RPCGetPacketFactory.
CPacketFactory::CPacketFactory() {
    RPCBuildHardpointDictionary();
}

// Frees every record (and its std::string) and nulls the node's value; the std::map member
// and the base destructor do the rest. Reached through CRPCRefObject::Release.
// Retail: 0x06d95f30
CPacketFactory::~CPacketFactory() {
    for (std::map<unsigned int, PacketTypeInfo*>::iterator it = m_Types.begin();
         it != m_Types.end(); ++it) {
        delete it->second;
        it->second = nullptr;
    }
}

// Variables local to this file.
namespace
{
    // The packet factory singleton, written once and never cleared.
    CPacketFactory* g_RPCPacketFactory = nullptr;
} // namespace

// Return the cached singleton, else construct and publish it (null included,
// since VC6 operator new returned null rather than throwing; nothrow new is the same
// contract).
// Retail: 0x06d95e50
CPacketFactory* RPCGetPacketFactory() {
    if (g_RPCPacketFactory != nullptr) {
        return g_RPCPacketFactory;
    }
    g_RPCPacketFactory = new (std::nothrow) CPacketFactory();
    return g_RPCPacketFactory;
}

// The same code as RemoteClient's and RemoteServer's: a find of the id
// (PACKET_REGISTER_DUPLICATE when it is in the map), a new record with the factory field
// zeroed, the factory and the name assigned (no null test of the name), then the record
// stored through the map's operator[]. Nothing is range-checked.
// Retail: 0x06d960a0
int CPacketFactory::RegisterType(unsigned int packetID, const char* name,
                                    PacketFactoryFn factory) {
    if (m_Types.find(packetID) != m_Types.end()) {
        return PACKET_REGISTER_DUPLICATE;
    }
    PacketTypeInfo* info = new PacketTypeInfo();
    info->Factory = factory;
    info->Name = name;
    m_Types[packetID] = info;
    return 0;
}

// A null outPacket returns PACKET_ALLOCATE_NULL_OUT; the id is (channel word << 16) | opcode
// word; an unknown id returns PACKET_ALLOCATE_UNKNOWN_TYPE; otherwise the factory's own answer
// is returned. *outPacket is not pre-cleared here: every factory does that.
// Retail: 0x06d96300
int CPacketFactory::Allocate(unsigned int channel, unsigned int opcode,
                                CDAPacket** outPacket) {
    if (outPacket == nullptr) {
        return PACKET_ALLOCATE_NULL_OUT;
    }
    const unsigned int packetID = ((channel & 0xffff) << 16) | (opcode & 0xffff);
    std::map<unsigned int, PacketTypeInfo*>::const_iterator it = m_Types.find(packetID);
    if (it == m_Types.end()) {
        return PACKET_ALLOCATE_UNKNOWN_TYPE;
    }
    return it->second->Factory(outPacket);
}

// IServerImpl::DumpPacketStats and the IClient proxy's stats dump both land here. The
// argument is a file name passed straight to fopen(.., "w"); nothing happens when the open
// fails. Rows go in ascending id order; RPCFindWireStats supplies the counters (inserting a
// zeroed record for an id never counted) and a row is skipped only when OutCount and InCount
// are both zero.
// Retail: 0x06d961b0
void CPacketFactory::DumpStats(const char* name) const {
    FILE* file = fopen(name, "w");
    if (file == nullptr) {
        return;
    }
    fprintf(file,
            "Packet Name,In Count,In Max Size,In Avg Size,In Total Bytes,"
            "Exec Time Total,Exec Time Avg,"
            "Out Count,Out Max Size,Out Avg Size,Out Total Bytes\n\n");
    for (std::map<unsigned int, PacketTypeInfo*>::const_iterator it = m_Types.begin();
         it != m_Types.end(); ++it) {
        const PacketTypeInfo* info = it->second;
        const PacketWireStats* stats = RPCFindWireStats(it->first);
        if (stats->OutCount == 0 && stats->InCount == 0) {
            continue;
        }
        // The original's format string includes the comma.
        fprintf(file, "%s,", info->Name.c_str());
        fprintf(file, "%u,%u,%u,%u,%f,%f,",
                stats->InCount, stats->InMaxSize, stats->InAvgSize, stats->InTotalBytes,
                stats->ExecTimeTotal, stats->ExecTimeAvg);
        fprintf(file, "%u,%u,%u,%u",
                stats->OutCount, stats->OutMaxSize, stats->OutAvgSize, stats->OutTotalBytes);
        fprintf(file, "\n");
    }
    fclose(file);
}

// ===========================================================================
// The codec statistics tails -- RPCFindWireStats plus the inline accumulator every Encode
// and Decode ends with. See the note above PacketWireStats.
// ===========================================================================

std::map<unsigned int, PacketWireStats> g_RPCPacketStats;

// std::map::operator[] with the id as the key, so an id seen for the first time gets a
// zeroed record.
// Retail: 0x06da16b0
PacketWireStats* RPCFindWireStats(unsigned int packetID) {
    return &g_RPCPacketStats[packetID];
}

void RPCRecordEncodedPacket(unsigned int packetID, unsigned int length) {
    PacketWireStats* stats = RPCFindWireStats(packetID);
    ++stats->OutCount;
    stats->OutTotalBytes += length;
    if (length > stats->OutMaxSize) {
        stats->OutMaxSize = length;
    }
    stats->OutAvgSize = stats->OutTotalBytes / stats->OutCount;
}

void RPCRecordDecodedPacket(unsigned int packetID, unsigned int length) {
    PacketWireStats* stats = RPCFindWireStats(packetID);
    // The decoder's own length excludes the two header bytes, so every term gets +2.
    const unsigned int accounted = length + 2;
    ++stats->InCount;
    stats->InTotalBytes += accounted;
    // As in the original: compares the unadjusted length against InMaxSize + 2, then stores
    // length + 2, so a new maximum has to beat the old one by more than four. The original's
    // CREATELOOT decoder does the same.
    if (length > stats->InMaxSize + 2) {
        stats->InMaxSize = accounted;
    }
    stats->InAvgSize = stats->InTotalBytes / stats->InCount;
}

// The three per-channel registrators live in PacketRegistry.cpp.

// ===========================================================================
// PacketQueue / RPCConnection -- the original's CDAConnection and its four queues.
// The queue stores the packet pointer by value in its own std::deque block; CDAPacket's
// Field_0x08 is not a link.
// ===========================================================================

// --- PacketQueue ---------------------------------------------------------------------
// The mode byte comes from Start()'s argument; the rest is a std::deque<CDAPacket*>.
PacketQueue::PacketQueue(unsigned char inMode) : m_Mode(inMode) {
}

void PacketQueue::Push(CDAPacket* packet) {
    // No null test, as in the original.
    m_Packets.push_back(packet);
}

CDAPacket* PacketQueue::Pop() {
    if (m_Packets.empty()) {
        return nullptr;
    }
    CDAPacket* packet = m_Packets.front();
    m_Packets.pop_front();
    return packet;
}

// One arm of the RPCConnection destructor: pop and delete while the queue is non-empty; a
// null front stops it. The packet is deleted through its virtual destructor, not released:
// its use count is ignored.
void PacketQueue::DestroyAll() {
    while (!m_Packets.empty()) {
        CDAPacket* packet = m_Packets.front();
        if (packet == nullptr) {
            break;
        }
        m_Packets.pop_front();
        delete packet;
    }
}

// --- RPCConnection: the original's CDAConnection ----------------------------------
// Zeroes the four queue pointers, the mode and the started flag, as the original's
// RPCCreateConnection does, and nothing more.
RPCConnection::RPCConnection()
    : m_ServerBoundRead(nullptr)
    , m_ServerBoundWrite(nullptr)
    , m_ClientBoundRead(nullptr)
    , m_ClientBoundWrite(nullptr)
    , m_Mode(0)
    , m_Started(false) {
}

// IServerImpl::Connect passes 1; the body tests bit 0 then bit 1.
// Retail: 0x06d85b60
unsigned int RPCConnection::Start(unsigned int inMode) {
    if (m_Started) {
        return START_ALREADY_ON;
    }

    const unsigned char modeByte = (unsigned char)inMode;

    if ((inMode & MODE_SINGLE_BUFFERED) != 0) {
        // Two queues, the server-bound and the client-bound read queue.
        m_ServerBoundRead = new (std::nothrow) PacketQueue(modeByte);
        m_ClientBoundRead = new (std::nothrow) PacketQueue(modeByte);
        if (m_ServerBoundRead == nullptr || m_ClientBoundRead == nullptr) {
            return START_ALLOC_FAILED;
        }
    } else if ((inMode & MODE_DOUBLE_BUFFERED) != 0) {
        // Four queues, allocated in the original's order, all checked before succeeding.
        m_ServerBoundRead  = new (std::nothrow) PacketQueue(modeByte);
        m_ClientBoundRead  = new (std::nothrow) PacketQueue(modeByte);
        m_ClientBoundWrite = new (std::nothrow) PacketQueue(modeByte);
        m_ServerBoundWrite = new (std::nothrow) PacketQueue(modeByte);
        if (m_ServerBoundRead == nullptr || m_ClientBoundRead == nullptr ||
            m_ClientBoundWrite == nullptr || m_ServerBoundWrite == nullptr) {
            return START_ALLOC_FAILED;
        }
    } else {
        return START_BAD_MODE;
    }

    m_Started = true;
    m_Mode = inMode;
    return START_OK;
}

// One arm of the destructor: if the queue exists, drain it destroying every packet, then
// the deque destructor and the free of the queue. The member is not cleared -- the whole
// connection is freed right after.
void RPCConnection::DestroyQueue(PacketQueue* queue) {
    if (queue == nullptr) {
        return;
    }
    queue->DestroyAll();
    delete queue;
}

// Run by IServerImpl::Shutdown before the free: the queues in the order client-bound write,
// server-bound write, client-bound read, server-bound read (the original deletes its unused
// CRITICAL_SECTION first). It touches no other field.
// Retail: 0x06d857c0
RPCConnection::~RPCConnection() {
    DestroyQueue(m_ClientBoundWrite);
    DestroyQueue(m_ServerBoundWrite);
    DestroyQueue(m_ClientBoundRead);
    DestroyQueue(m_ServerBoundRead);
}

// The write queue when there is one, otherwise the read queue; PUSH_NO_QUEUE when neither
// exists. IServerImpl::PushToServer tail-jumps into it and drops the packet when its
// connection pointer is null. No packet test, no lock.
// Retail: 0x06d86150
unsigned int RPCConnection::PushServerBound(CDAPacket* packet) {
    PacketQueue* queue = (m_ServerBoundWrite != nullptr) ? m_ServerBoundWrite : m_ServerBoundRead;
    if (queue == nullptr) {
        return PUSH_NO_QUEUE;
    }
    queue->Push(packet);
    return PUSH_OK;
}

// Reads the server-bound read queue only; drained by the client pump (RPCClientPump). Null
// queue or size 0 -> nullptr. No lock.
// Retail: 0x06d86580
CDAPacket* RPCConnection::PopServerBound() {
    return (m_ServerBoundRead != nullptr) ? m_ServerBoundRead->Pop() : nullptr;
}

// Called from the IClient proxy's packet send: the client-bound write queue, else the
// client-bound read queue, else PUSH_NO_QUEUE. No packet test, no lock.
// Retail: 0x06d85e00
unsigned int RPCConnection::PushClientBound(CDAPacket* packet) {
    PacketQueue* queue = (m_ClientBoundWrite != nullptr) ? m_ClientBoundWrite : m_ClientBoundRead;
    if (queue == nullptr) {
        return PUSH_NO_QUEUE;
    }
    queue->Push(packet);
    return PUSH_OK;
}

// Reads the client-bound read queue only; drained by IServerImpl::Update. Null queue or
// size 0 -> nullptr. No lock.
// Retail: 0x06d864a0
CDAPacket* RPCConnection::PopClientBound() {
    return (m_ClientBoundRead != nullptr) ? m_ClientBoundRead->Pop() : nullptr;
}

// ===========================================================================
// Module-wide transport state
// ===========================================================================
RPCConnection* g_RPCConnection = nullptr;
IClient* g_RealClient = nullptr;
IChatClient* g_RealChatClient = nullptr;
char g_CallerModulePath[260] = { 0 };

// Return the cached singleton, creating it on the first call (caching null
// again when operator new fails). It does not start the connection.
// Retail: 0x06d88280
RPCConnection* RPCCreateConnection() {
    if (g_RPCConnection == nullptr) {
        g_RPCConnection = new (std::nothrow) RPCConnection();
    }
    return g_RPCConnection;
}
