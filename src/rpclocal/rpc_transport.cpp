// The transport of rpclocal: the refcounted packet base, the packet-type registry and the
// CDAConnection queues. The classes are declared in rpc_transport.h.
//
// Retail: rpclocal.dll.

#include "rpc_transport.h"
#include "rpc_payloads.h"
#include "rpc_containers.h"
#include "server_types.h"
#include "rpc_packet_classes.h"

#include <new>
#include <ostream>
#include <cstring>
#include <cstdio>

// ===========================================================================
// CRPCRefObject -- the refcounted root, vtable 06db3c54.
// ===========================================================================

// FUN_06d8f4c0: only restores the vtable.
CRPCRefObject::~CRPCRefObject() {
}

// FUN_06d8f4a0. Only the decrement that reaches zero destroys; a count already at zero is
// returned untouched.
unsigned int CRPCRefObject::Release() {
    if (m_UsageCount == 0) {
        return m_UsageCount;
    }
    --m_UsageCount;
    if (m_UsageCount != 0) {
        return m_UsageCount;
    }
    delete this;                                         // scalar deleting dtor, arg 1
    return 0;
}

// ===========================================================================
// CDAPacket -- the original's packet base class, 0x20 bytes.
// ===========================================================================

// The five CDAPacket stores every retail packet constructor makes (e.g. FUN_06d9af10):
// +0x04 = 1 (CRPCRefObject's), +0x08 = 0, +0x10 = 0, +0x1c = 0, +0x0c = the packet id.
// +0x14 and +0x18 are left alone.
CDAPacket::CDAPacket(unsigned int inPacketID)
    : Field_0x08(nullptr), m_PacketID(inPacketID), m_MarshalCursor(0), m_MarshalError(0) {
}

// FUN_06da1370.
CDAPacket::~CDAPacket() {
}

// FUN_06da1380: the 16-bit wire header, opcode's low 12 bits | channel byte << 8.
unsigned short RPCPacketHeaderWord(unsigned int packetID) {
    const unsigned int opcode = packetID & 0xfff;
    const unsigned int channelByte = (packetID >> 16) & 0xff;
    return (unsigned short)(opcode | (channelByte << 8));
}

// CDAPacket's own slot +0x04, 06da13d0: the header and nothing else. Five of the 162
// classes keep it (their vtables hold 06da13d0); the rest override it with their codec.
unsigned int CDAPacket::Encode(unsigned char** bufferHolder, unsigned int capacity,
                                 unsigned int* outLength) {
    return RPCEncodeWireEmptyInline(*this, bufferHolder, capacity, outLength);
}

// CDAPacket's own slot +0x08, 06da1470.
unsigned int CDAPacket::Decode(const unsigned char* buffer, unsigned int size,
                                 unsigned int* outLength) {
    return RPCDecodeWireEmptyInline(*this, buffer, size, outLength);
}

// Slot +0x0c: the shared `RET 0x4` body 150 classes keep. Twelve override it.
void CDAPacket::Dump(std::ostream&) const {
}

// The two links every node starts with.
struct RPCEmbeddedListNode {
    RPCEmbeddedListNode* next;     // +0x00
    RPCEmbeddedListNode* prev;     // +0x04
};

// The 0x0c MSVCP60 std::list header, as every embedded list in this module wears it.
// Type-agnostic on purpose: the node size comes from the caller, so one body covers
// node sizes 0x0c, 0x10, 0x14 and 0x50 alike.
struct RPCEmbeddedListHeader {
    unsigned char allocator;        // +0x00
    unsigned char Pad_0x01[3];      // +0x01
    RPCEmbeddedListNode* head;     // +0x04  the sentinel node
    unsigned int size;              // +0x08
};

// As in FUN_06d9d4f0 (the CHARACTERINFO ctor; the other list-building ctors differ only in
// offset and node size). Nothing is tested, not even the operator new result; the
// sentinel's value bytes are left as operator new returned them.
void RPCPacketBuildListSentinel(void* listHeader, unsigned int nodeSize) {
    RPCEmbeddedListHeader* header = static_cast<RPCEmbeddedListHeader*>(listHeader);
    header->allocator = 0;
    RPCEmbeddedListNode* sentinel =
        static_cast<RPCEmbeddedListNode*>(::operator new(nodeSize));
    sentinel->next = sentinel;
    sentinel->prev = sentinel;
    header->size = 0;
    header->head = sentinel;
}

// FUN_06d9d1f0's list half: FUN_06d901f0 (list::erase) in a loop, then the sentinel.
void RPCPacketDestroyEmbeddedList(void* listHeader) {
    RPCEmbeddedListHeader* header = static_cast<RPCEmbeddedListHeader*>(listHeader);
    RPCEmbeddedListNode* sentinel = header->head;
    RPCEmbeddedListNode* node = sentinel->next;
    while (node != sentinel) {
        RPCEmbeddedListNode* erased = node;
        node = node->next;
        erased->prev->next = erased->next;
        erased->next->prev = erased->prev;
        ::operator delete(erased);
        --header->size;
    }
    ::operator delete(header->head);
    header->head = nullptr;
    header->size = 0;
}

// ===========================================================================
// RPCMarshalStream -- see the derivation in rpc_transport.h.
// ===========================================================================

const double RPCMarshalStream::ORIENTATION_SCALE = 127.0;
const double RPCMarshalStream::ORIENTATION_INV_SCALE = 0.007874015748031496;
const double RPCMarshalStream::PERCENT_SCALE = 255.0;
const double RPCMarshalStream::PERCENT_INV_SCALE = 0.00392156862745098;
// DAT_06db6554 is a FLOAT (cd cc cc 3d), widened by the FMUL; DAT_06db6558 is the
// double 14 14 14 14 14 14 a4 3f.
const double RPCMarshalStream::TENTH_SCALE = 0.10000000149011612;
const double RPCMarshalStream::TENTH_INV_SCALE = 0.0392156862745098;

RPCMarshalStream::RPCMarshalStream(CDAPacket& inPacket, void* inBuffer,
                                     unsigned int inCapacity)
    : m_Packet(inPacket) {
    m_Packet.m_MarshalCursor = 0;
    m_Packet.m_MarshalLimit = inCapacity;
    m_Packet.SetMarshalBuffer(static_cast<unsigned char*>(inBuffer));
    m_Packet.m_MarshalError = 0;
}

// The shared prologue: advance, bounds-check, then short-circuit if the stream has already
// failed. m_MarshalCursor == m_MarshalLimit is still in bounds (JBE).
bool RPCMarshalStream::Advance(unsigned int width, unsigned int errorCode) {
    m_Packet.m_MarshalCursor += width;
    if (m_Packet.m_MarshalCursor > m_Packet.m_MarshalLimit) {
        m_Packet.m_MarshalError = errorCode;
    }
    return m_Packet.m_MarshalError == 0;
}

// The bare cursor bump, with no access and no pointer move. See the note on the
// declaration: ch1 0x12 PLAYER_TRADE is the codec that needs the two apart.
bool RPCMarshalStream::Reserve(unsigned int width, unsigned int errorCode) {
    return Advance(width, errorCode);
}

// The JC variant: continues only while m_MarshalCursor < m_MarshalLimit, where every other bounds
// check in the module lets m_MarshalCursor == m_MarshalLimit through. The advanced cursor is stored
// before the test, so a failure still leaves it moved.
bool RPCMarshalStream::AdvanceStrict(unsigned int width, unsigned int errorCode) {
    m_Packet.m_MarshalCursor += width;
    if (m_Packet.m_MarshalCursor >= m_Packet.m_MarshalLimit) {
        return false;
    }
    (void)errorCode;   // retail returns the code, it does not store it -- see the header
    return true;
}

// FUN_06da14f0.
bool RPCMarshalStream::PutWideString(const wchar_t* text) {
    if (!AdvanceStrict(2, ENCODE_OVERFLOW)) {
        return false;
    }
    unsigned int length = 0;
    if (text != nullptr) {
        while (text[length] != 0) {
            ++length;
        }
    }
    const unsigned short count = (unsigned short)(length & 0xffff);
    unsigned char* ptr = m_Packet.MarshalBuffer();
    memcpy(ptr, &count, sizeof(count));
    // Retail writes the advanced pointer back only on the success path: both failure exits
    // leave it in place even though the length word is already written.
    unsigned char* local = ptr + 2;
    const unsigned int bytes = (unsigned int)count * 2;
    if (!AdvanceStrict(bytes, ENCODE_OVERFLOW)) {
        return false;
    }
    if (bytes != 0 && text != nullptr) {
        memcpy(local, text, bytes);
    }
    m_Packet.SetMarshalBuffer(local + bytes);
    return true;
}

// FUN_06da1580.
bool RPCMarshalStream::GetWideString(wchar_t*& outText) {
    if (!AdvanceStrict(2, DECODE_OVERRUN)) {
        return false;
    }
    unsigned char* ptr = m_Packet.MarshalBuffer();
    unsigned short count = 0;
    memcpy(&count, ptr, sizeof(count));
    unsigned char* after = ptr + 2;
    const unsigned int bytes = (unsigned int)count * 2;
    if (!AdvanceStrict(bytes, DECODE_OVERRUN)) {
        return false;
    }
    outText = nullptr;
    if (count == 0) {
        // Retail quirk: this path skips the only store of the advanced pointer, so the
        // length word's two bytes move the cursor but not MarshalBuffer(). Reproduced.
        return true;
    }
    wchar_t* block = static_cast<wchar_t*>(
        ::operator new(bytes + 2, std::nothrow));                     // bare new in retail
    memcpy(block, after, bytes);
    block[count] = 0;
    outText = block;
    m_Packet.SetMarshalBuffer(after + bytes);
    return true;
}

bool RPCMarshalStream::PutDwordUncounted(unsigned int value) {
    if (m_Packet.m_MarshalError != 0) {
        return false;
    }
    unsigned char* ptr = m_Packet.MarshalBuffer();
    memcpy(ptr, &value, sizeof(value));
    m_Packet.m_MarshalPtr += 4;
    return true;
}

bool RPCMarshalStream::GetDwordUncounted(unsigned int& outValue) {
    if (m_Packet.m_MarshalError != 0) {
        return false;
    }
    const unsigned char* ptr = m_Packet.MarshalBuffer();
    memcpy(&outValue, ptr, sizeof(outValue));
    m_Packet.m_MarshalPtr += 4;
    return true;
}

bool RPCMarshalStream::PutDword(unsigned int value) {
    if (!Advance(4, ENCODE_OVERFLOW)) {
        return false;
    }
    unsigned char* ptr = m_Packet.MarshalBuffer();
    memcpy(ptr, &value, sizeof(value));
    m_Packet.m_MarshalPtr += 4;
    return true;
}

bool RPCMarshalStream::PutWord(unsigned short value) {
    if (!Advance(2, ENCODE_OVERFLOW)) {
        return false;
    }
    unsigned char* ptr = m_Packet.MarshalBuffer();
    memcpy(ptr, &value, sizeof(value));
    m_Packet.m_MarshalPtr += 2;
    return true;
}

// See the note on the declaration. No Advance, no check; covers both the inlined
// LAB_06da13d0 and the out-of-line FUN_06da1380.
void RPCMarshalStream::PutHeaderUnchecked(unsigned short value) {
    unsigned char* ptr = m_Packet.MarshalBuffer();
    memcpy(ptr, &value, sizeof(value));
    m_Packet.m_MarshalPtr += 2;
    // Set, not advanced -- the same only because the cursor is 0 at every site.
    m_Packet.m_MarshalCursor = 2;
    // FUN_06da1380 itself never touches this field; its callers store its always-zero
    // return value here.
    m_Packet.m_MarshalError = 0;
}

bool RPCMarshalStream::PutByte(unsigned char value) {
    if (!Advance(1, ENCODE_OVERFLOW)) {
        return false;
    }
    unsigned char* ptr = m_Packet.MarshalBuffer();
    *ptr = value;
    m_Packet.m_MarshalPtr += 1;
    return true;
}

bool RPCMarshalStream::PutFloat(float value) {
    if (!Advance(4, ENCODE_OVERFLOW)) {
        return false;
    }
    unsigned char* ptr = m_Packet.MarshalBuffer();
    memcpy(ptr, &value, sizeof(value));
    m_Packet.m_MarshalPtr += 4;
    return true;
}

// The cursor is advanced by the whole run first, then the run is copied. A zero-length run
// cannot fail. The source is not tested.
bool RPCMarshalStream::PutBytes(const void* source, unsigned int count) {
    if (!Advance(count, ENCODE_OVERFLOW)) {
        return false;
    }
    if (count != 0) {
        memcpy(m_Packet.MarshalBuffer(), source, count);
    }
    m_Packet.m_MarshalPtr += count;
    return true;
}

// The cursor moves over count bytes and nothing is written -- the three-byte holes of
// ch2 0x4e SETDIRECTIVE (see rpc_wire_ch2.cpp), which retail fills from its own
// uninitialised stack temporary. Same bounds check as PutBytes.
bool RPCMarshalStream::PutGap(unsigned int count) {
    if (!Advance(count, ENCODE_OVERFLOW)) {
        return false;
    }
    m_Packet.m_MarshalPtr += count;
    return true;
}

// Float times scale, MSVCRT ftol, one byte. ftol truncates toward zero, as the cast does.
bool RPCMarshalStream::PutQuantized(float value, double scale) {
    const long scaled = (long)((double)value * scale);
    return PutByte((unsigned char)((unsigned long)scaled & 0xff));
}

// The FIREWEAPON middle tier: the same truncating ftol, stored as a word.
bool RPCMarshalStream::PutQuantizedWord(float value, double scale) {
    const long scaled = (long)((double)value * scale);
    return PutWord((unsigned short)((unsigned long)scaled & 0xffff));
}

// The SENDCOMM tier: float times 0.1f, times 255.0, ftol, one byte. Two separate
// multiplies on purpose -- see the note on the declaration.
bool RPCMarshalStream::PutQuantizedTwoStage(float value, double scale1, double scale2) {
    const double stage1 = (double)value * scale1;
    const long scaled = (long)(stage1 * scale2);
    return PutByte((unsigned char)((unsigned long)scaled & 0xff));
}

bool RPCMarshalStream::GetDword(unsigned int& outValue) {
    if (!Advance(4, DECODE_OVERRUN)) {
        return false;
    }
    const unsigned char* ptr = m_Packet.MarshalBuffer();
    memcpy(&outValue, ptr, sizeof(outValue));
    m_Packet.m_MarshalPtr += 4;
    return true;
}

bool RPCMarshalStream::GetWord(unsigned short& outValue) {
    if (!Advance(2, DECODE_OVERRUN)) {
        return false;
    }
    const unsigned char* ptr = m_Packet.MarshalBuffer();
    memcpy(&outValue, ptr, sizeof(outValue));
    m_Packet.m_MarshalPtr += 2;
    return true;
}

bool RPCMarshalStream::GetByte(unsigned char& outValue) {
    if (!Advance(1, DECODE_OVERRUN)) {
        return false;
    }
    const unsigned char* ptr = m_Packet.MarshalBuffer();
    outValue = *ptr;
    m_Packet.m_MarshalPtr += 1;
    return true;
}

bool RPCMarshalStream::GetFloat(float& outValue) {
    if (!Advance(4, DECODE_OVERRUN)) {
        return false;
    }
    const unsigned char* ptr = m_Packet.MarshalBuffer();
    memcpy(&outValue, ptr, sizeof(outValue));
    m_Packet.m_MarshalPtr += 4;
    return true;
}

// The destination is not tested either: retail decoders copy into it once the bounds check
// has passed.
bool RPCMarshalStream::GetBytes(void* dest, unsigned int count) {
    if (!Advance(count, DECODE_OVERRUN)) {
        return false;
    }
    if (count != 0) {
        memcpy(dest, m_Packet.MarshalBuffer(), count);
    }
    m_Packet.m_MarshalPtr += count;
    return true;
}

// The decode-side twin of PutGap: consumes count bytes and stores none of them.
bool RPCMarshalStream::GetGap(unsigned int count) {
    if (!Advance(count, DECODE_OVERRUN)) {
        return false;
    }
    m_Packet.m_MarshalPtr += count;
    return true;
}

// The encoders inline this pair (CREATESHIP 06d9803b / 06d980d8, CREATESOLAR 06dac923 /
// 06dac9aa, SETREPUTATION, the ch1 blobs).
bool RPCMarshalStream::PutSizedBlock(unsigned int size, const void* buffer) {
    if (!PutDword(size)) {
        return false;
    }
    return PutBytes(buffer, size);
}

// FUN_06da1620. Retail takes one pointer to the contiguous {size, buffer} pair (RET 4); the
// port passes the two fields as separate references. Retail allocates BEFORE the second
// bounds check, so the pointer is stored even when the read then fails -- the packet's
// destructor frees it either way.
bool RPCMarshalStream::GetSizedBlock(unsigned int& outSize, void*& outBuffer) {
    if (!GetDword(outSize)) {
        return false;
    }
    outBuffer = ::operator new(outSize, std::nothrow);                   // untested
    return GetBytes(outBuffer, outSize);
}

// The inverse of PutQuantized: the byte is sign-extended, then multiplied by the
// reciprocal (DAT_06db3fe0), so the 127.0 scale covers [-1,1].
bool RPCMarshalStream::GetQuantizedSigned(float& outValue, double invScale) {
    unsigned char raw = 0;
    if (!GetByte(raw)) {
        return false;
    }
    const double signedValue = (double)(signed char)raw;
    outValue = (float)(signedValue * invScale);
    return true;
}

// The word is sign-extended, so the 32767.0 scale covers [-1,+1].
bool RPCMarshalStream::GetQuantizedWordSigned(float& outValue, double invScale) {
    unsigned short raw = 0;
    if (!GetWord(raw)) {
        return false;
    }
    const double signedValue = (double)(short)raw;
    outValue = (float)(signedValue * invScale);
    return true;
}

// The 255.0 family (equipment status, collision-group health) widens without sign, so the
// byte covers [0,+1] and 0xff is +1.0.
bool RPCMarshalStream::GetQuantizedUnsigned(float& outValue, double invScale) {
    unsigned char raw = 0;
    if (!GetByte(raw)) {
        return false;
    }
    const double unsignedValue = static_cast<double>((unsigned int)raw);
    outValue = static_cast<float>(unsignedValue * invScale);
    return true;
}

// ===========================================================================
// CPacketFactory -- the retail packet-type registry.
// Registration call: FUN_06d960a0(packetFactory, channel << 16 | opcode, name, factory).
// ===========================================================================

// The body FUN_06d95e50 inlines after operator new(0x1c): the CRPCRefObject base, the empty
// map at +0x08, vtable 06db3e18, then FUN_06da2820 builds the hardpoint-name dictionary the
// CREATESHIP / CREATESOLAR equipment codec reads.
CPacketFactory::CPacketFactory() {
    RPCBuildHardpointDictionary();
}

// FUN_06d95f30: frees every record (and its std::string) and nulls the node's value; the
// std::map member and the base destructor do the rest. The scalar deleting destructor is
// FUN_06d964c0 (vtable 06db3e18 slot 0), reached through CRPCRefObject::Release.
CPacketFactory::~CPacketFactory() {
    for (std::map<unsigned int, PacketTypeInfo*>::iterator it = m_Types.begin();
         it != m_Types.end(); ++it) {
        delete it->second;
        it->second = nullptr;
    }
}

// .data:DAT_06dbbe38 -- the packet factory singleton, written once and never cleared.
static CPacketFactory* g_RPCPacketFactory = nullptr;

// FUN_06d95e50: return the cached singleton, else construct and publish it (null included,
// since VC6 operator new returned null rather than throwing; nothrow new is the same
// contract).
CPacketFactory* RPCGetPacketFactory() {
    if (g_RPCPacketFactory != nullptr) {
        return g_RPCPacketFactory;
    }
    g_RPCPacketFactory = new (std::nothrow) CPacketFactory();
    return g_RPCPacketFactory;
}

// FUN_06d960a0: lower_bound on the id (FUN_06d96e60); a duplicate returns 0x42, otherwise
// a 0x14-byte record (factory at +0x00, std::string name at +0x04) is inserted. Nothing is
// range-checked.
int CPacketFactory::RegisterType(unsigned int packetID, const char* name,
                                    PacketFactoryFn factory) {
    std::map<unsigned int, PacketTypeInfo*>::iterator it = m_Types.lower_bound(packetID);
    if (it != m_Types.end() && it->first == packetID) {
        return PACKET_REGISTER_DUPLICATE;
    }
    PacketTypeInfo* info = new PacketTypeInfo;
    info->factory = factory;
    info->name = name;
    m_Types.insert(it, std::map<unsigned int, PacketTypeInfo*>::value_type(packetID, info));
    return 0;
}

// FUN_06d96300(m_PacketFactory, channel, opcode, &outPacket): a null out returns 4; the id is
// (channel word << 16) | opcode word; an unknown id returns 0x19; otherwise the factory's
// own answer is returned. *outPacket is not pre-cleared here: every factory does that.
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
    return it->second->factory(outPacket);
}

// FUN_06d961b0 -- IServerImpl::DumpPacketStats (0x06d8f480) and IClient slot 125 both land
// here. The argument is a file name passed straight to fopen(.., "w"); nothing happens when
// the open fails. Rows go in ascending id order; FUN_06da16b0 supplies the counters
// (inserting a zeroed record for an id never counted) and a row is skipped only when
// outCount and inCount are both zero.
void CPacketFactory::DumpStats(const char* name) const {
    FILE* file = fopen(name, "w");
    if (file == nullptr) {
        return;
    }
    fprintf(file,                                       // .rdata:06db3e40
            "Packet Name,In Count,In Max Size,In Avg Size,In Total Bytes,"
            "Exec Time Total,Exec Time Avg,"
            "Out Count,Out Max Size,Out Avg Size,Out Total Bytes\n\n");
    for (std::map<unsigned int, PacketTypeInfo*>::const_iterator it = m_Types.begin();
         it != m_Types.end(); ++it) {
        const PacketTypeInfo* info = it->second;
        const PacketWireStats* stats = RPCFindWireStats(it->first);
        if (stats->outCount == 0 && stats->inCount == 0) {
            continue;
        }
        // The format at .rdata:06db3e3c includes the comma.
        fprintf(file, "%s,", info->name.c_str());
        fprintf(file, "%u,%u,%u,%u,%f,%f,",
                stats->inCount, stats->inMaxSize, stats->inAvgSize, stats->inTotalBytes,
                stats->execTimeTotal, stats->execTimeAvg);
        fprintf(file, "%u,%u,%u,%u",
                stats->outCount, stats->outMaxSize, stats->outAvgSize, stats->outTotalBytes);
        fprintf(file, "\n");
    }
    fclose(file);
}

// ===========================================================================
// The codec statistics tails -- retail FUN_06da16b0 plus the inline accumulator every
// Encode and Decode slot ends with. See the derivation above PacketWireStats.
// ===========================================================================

// retail .data:06dbbf4c
std::map<unsigned int, PacketWireStats> g_RPCPacketStats;

// FUN_06da16b0: FUN_06da1730 on the map at .data:06dbbf4c with the id as the key --
// std::map::operator[], so an id seen for the first time gets a zeroed record.
PacketWireStats* RPCFindWireStats(unsigned int packetID) {
    return &g_RPCPacketStats[packetID];
}

void RPCRecordEncodedPacket(unsigned int packetID, unsigned int length) {
    PacketWireStats* stats = RPCFindWireStats(packetID);
    ++stats->outCount;
    stats->outTotalBytes += length;
    if (length > stats->outMaxSize) {
        stats->outMaxSize = length;
    }
    stats->outAvgSize = stats->outTotalBytes / stats->outCount;
}

void RPCRecordDecodedPacket(unsigned int packetID, unsigned int length) {
    PacketWireStats* stats = RPCFindWireStats(packetID);
    // The decoder's own length excludes the two header bytes, so every term gets +2.
    const unsigned int accounted = length + 2;
    ++stats->inCount;
    stats->inTotalBytes += accounted;
    // Retail quirk: compares the unadjusted length against inMaxSize + 2, then stores length + 2,
    // so a new maximum has to beat the old one by more than four. Same in the CREATELOOT
    // decoder (06d9313b). Kept as written.
    if (length > stats->inMaxSize + 2) {
        stats->inMaxSize = accounted;
    }
    stats->inAvgSize = stats->inTotalBytes / stats->inCount;
}

// The three per-channel registrators live in rpc_packet_registry.cpp.

// ===========================================================================
// PacketQueue / CRPCConnection -- retail CDAConnection (0x30 bytes) and its four queues.
// The queue stores the packet pointer by value in its own std::deque block (FUN_06d8cb70);
// CDAPacket+0x08 is not a link. Layout evidence is in the header.
// ===========================================================================

// --- PacketQueue: retail's operator_new(0x30) queue object -------------------------
// The mode byte at +0x00 comes from FUN_06d85b60's argument; everything above it is an
// MSVC6 std::deque<CDAPacket*>.
PacketQueue::PacketQueue(unsigned char inMode) : m_Mode(inMode) {
}

void PacketQueue::Push(CDAPacket* packet) {
    // No null test in retail (FUN_06d85e00 / FUN_06d86150).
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

// One arm of retail FUN_06d857c0: pop and delete while the queue is non-empty; a null front
// stops it. The packet is deleted through slot 0, not released: its use count is ignored.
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

// --- CRPCConnection: retail's operator_new(0x30) CDAConnection ----------------------
// FUN_06d88280 zeroes +0x00..+0x10 and the byte at +0x14 and stops there.
RPCConnection::RPCConnection()
    : m_ServerBoundRead(nullptr)
    , m_ServerBoundWrite(nullptr)
    , m_ClientBoundRead(nullptr)
    , m_ClientBoundWrite(nullptr)
    , m_Mode(0)
    , m_Started(false) {
    // +0x18..+0x2f (m_Lock) is left as raw heap, as FUN_06d88280 leaves it.
}

// FUN_06d85b60. IServerImpl::Connect passes 1; the body tests bit 0 then bit 1.
unsigned int RPCConnection::Start(unsigned int inMode) {
    if (m_Started) {
        return START_ALREADY_ON;
    }

    const unsigned char modeByte = (unsigned char)inMode;

    if ((inMode & MODE_SINGLE_BUFFERED) != 0) {
        // Two queues, at +0x00 and +0x08.
        m_ServerBoundRead = new (std::nothrow) PacketQueue(modeByte);
        m_ClientBoundRead = new (std::nothrow) PacketQueue(modeByte);
        if (m_ServerBoundRead == nullptr || m_ClientBoundRead == nullptr) {
            return START_ALLOC_FAILED;
        }
    } else if ((inMode & MODE_DOUBLE_BUFFERED) != 0) {
        // Four queues, allocated in retail's order +0x00, +0x08, +0x0c, +0x04, all checked
        // before succeeding.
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

    InitializeCriticalSection(&m_Lock);
    m_Started = true;
    m_Mode = inMode;
    return START_OK;
}

// One arm of retail FUN_06d857c0: if the queue exists, drain it destroying every packet,
// then the deque destructor (FUN_06d85ac0) and the free of the queue. The member is not
// cleared -- the whole connection is freed right after.
void RPCConnection::DestroyQueue(PacketQueue* queue) {
    if (queue == nullptr) {
        return;
    }
    queue->DestroyAll();
    delete queue;
}

// FUN_06d857c0, run by IServerImpl::Shutdown before the free: DeleteCriticalSection first
// and unconditionally, then the queues in the order +0x0c, +0x04, +0x08, +0x00. It touches
// no other field.
RPCConnection::~RPCConnection() {
    DeleteCriticalSection(&m_Lock);
    DestroyQueue(m_ClientBoundWrite);
    DestroyQueue(m_ServerBoundWrite);
    DestroyQueue(m_ClientBoundRead);
    DestroyQueue(m_ServerBoundRead);
}

// FUN_06d86150: the write queue when there is one, otherwise the read queue; 4 when neither
// exists. IServerImpl::PushToServer (0x06d8f460) tail-jumps into it and drops the packet
// when DAT_06dbbd58 is null. No packet test, no lock.
unsigned int RPCConnection::PushServerBound(CDAPacket* packet) {
    PacketQueue* queue = (m_ServerBoundWrite != nullptr) ? m_ServerBoundWrite : m_ServerBoundRead;
    if (queue == nullptr) {
        return PUSH_NO_QUEUE;
    }
    queue->Push(packet);
    return PUSH_OK;
}

// FUN_06d86580 -- reads +0x00 only; drained by IClient slot 16 (0x06d8efc0). Null queue or
// size 0 -> 0. No lock.
CDAPacket* RPCConnection::PopServerBound() {
    return (m_ServerBoundRead != nullptr) ? m_ServerBoundRead->Pop() : nullptr;
}

// FUN_06d85e00, called from IClient slot 9 (0x06d8f080): +0x0c, else +0x08, else 4. No
// packet test, no lock.
unsigned int RPCConnection::PushClientBound(CDAPacket* packet) {
    PacketQueue* queue = (m_ClientBoundWrite != nullptr) ? m_ClientBoundWrite : m_ClientBoundRead;
    if (queue == nullptr) {
        return PUSH_NO_QUEUE;
    }
    queue->Push(packet);
    return PUSH_OK;
}

// FUN_06d864a0 -- reads +0x08 only; drained by IServerImpl::Update. Null queue or size 0 ->
// 0. No lock.
CDAPacket* RPCConnection::PopClientBound() {
    return (m_ClientBoundRead != nullptr) ? m_ClientBoundRead->Pop() : nullptr;
}

// ===========================================================================
// Module-wide transport state (retail keeps the same things in .data)
// ===========================================================================
RPCConnection* g_RPCConnection = nullptr;        // retail .data:DAT_06dbbb5c
IClient* g_RealClient = nullptr;                  // retail .data:0x06dbbcd8
IChatClient* g_RealChatClient = nullptr;          // retail .data:0x06dbbcd4
char g_CallerModulePath[260] = { 0 };             // retail .data:0x06dbbbc0

// FUN_06d88280: return the cached singleton, creating it on the first call (caching null
// again when operator new fails). It does not start the connection.
RPCConnection* RPCCreateConnection() {
    if (g_RPCConnection == nullptr) {
        g_RPCConnection = new (std::nothrow) RPCConnection();
    }
    return g_RPCConnection;
}
