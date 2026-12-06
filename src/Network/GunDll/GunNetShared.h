// Pieces the DirectPlay transport classes share: the transport records at the start of received
// data, the record reader, the transport clock, the copy of a DirectPlay message into one
// allocator block, the synthetic end of session, the endpoint list and the event log writer.
//
// Received data is a sequence of records, each starting with a little-endian 16-bit type: types
// below 1000 belong to the transport (0: a latency probe, 8 bytes; 1: a clock record, an 8-byte
// head {type, state byte at +2, 16-bit offset at +4, 16-bit length at +6} and its data), any
// other type is application data that runs to the end of the buffer.
//
// Retail: gundll.dll, 0x10033230..0x100338ef, 0x10034340..0x100343df, the clock .data
// 0x10075470..0x10075497.

#pragma once

#include <windows.h>

#include <cstddef>

class CGunAllocator;
class CGunDP8Client;
class CGunEventQueue;
class CGunEndpoint;
struct GunHostPort;

// GunRecordContext::kind: the transport whose records the handler gets.
enum GunRecordContextKind : unsigned long
{
    GUN_RECORD_CONTEXT_CLIENT = 0, // CGunDP8Client
    GUN_RECORD_CONTEXT_PEER = 2,   // the peer transport (not rebuilt)
};

// The context a record handler gets (the client's +0x3c).
struct GunRecordContext
{
    GunRecordContextKind kind; // +0x00
    CGunDP8Client* client;     // +0x04 the transport that received the record
};

// The type word at the head of a transport record (GunHandleTransportRecord).
enum GunTransportRecordType : unsigned short
{
    GUN_RECORD_LATENCY = 0,
    GUN_RECORD_CLOCK = 1,
};

// GunClockRecord::phase: the half of a clock measurement.
enum GunClockPhase : unsigned char
{
    GUN_CLOCK_FIRST_HALF = 1,  // the client notes the time
    GUN_CLOCK_SECOND_HALF = 2, // the client takes the time since then out of its clock offset
};

// A head of a clock record (type GUN_RECORD_CLOCK).
struct GunClockRecord
{
    unsigned short type;       // +0x00 GUN_RECORD_CLOCK
    unsigned char phase;       // +0x02 GunClockPhase
    unsigned char Field_0x03;
    unsigned short offset;     // +0x04 bytes between the head and the data
    unsigned short length;     // +0x06 bytes of data
};

static_assert(sizeof(GunClockRecord) == 8, "clock record head");

// The receiver of application records in reply data (the glue's interface at +0x18, vtable
// 0x1004953c): slot 0, RET 0x18. Returns the bytes taken in its low 16 bits.
class CGunRecordSink
{
public:
    virtual unsigned long __stdcall OnRecord(const unsigned char* record, CGunDP8Client* client,
                                             GunRecordContext* context, unsigned long length,
                                             unsigned long time) = 0;
};

// A reader of records in a block of data (0x14 bytes, vtable 0x1004b21c), made for the data of a
// CONNECT_COMPLETE, an ENUM_HOSTS_RESPONSE or a clock record.
class CGunRecordReader
{
public:
    // 0x10034340
    CGunRecordReader(const unsigned char* data, unsigned long size, GunRecordContext* context,
                     CGunDP8Client* client);

    // Slot 0, 0x10034370: hands every record to Sink (types of 1000 and above, with the length
    // of the rest in 16 bits) or to GunHandleTransportRecord (the others), until the 16-bit
    // offset reaches Size.
    virtual void __stdcall Dispatch(CGunRecordSink* sink, unsigned long time);

private:
    const unsigned char* m_Data;     // +0x04
    unsigned long m_Size;            // +0x08
    GunRecordContext* m_Context;    // +0x0c
    CGunDP8Client* m_Client;         // +0x10
};

// 0x10033230: one transport record. Type 0: GunOnLatencyRecord, 8 bytes taken. Type 1:
// GunOnClockRecord, 8 + (Offset + Length in 16 bits) bytes taken. Other types: nothing done,
// 0 bytes taken.
unsigned long __stdcall GunHandleTransportRecord(const unsigned char* record, CGunDP8Client* client,
                                                 GunRecordContext* context, unsigned long time);
// 0x10033810 (__thiscall on the record): the probe's word at +4 minus Time plus timeGetTime()
// goes to the client (Kind 0, 0x100308f0) or the peer (Kind 2, 0x100362d0, not rebuilt).
void GunOnLatencyRecord(const unsigned char* record, CGunDP8Client* client, GunRecordContext* context,
                        unsigned long time);
// 0x10033860 (__thiscall on the record): the record goes to the client (Kind 0, 0x100309b0) or
// the peer (Kind 2, 0x10036900, not rebuilt).
void GunOnClockRecord(const GunClockRecord* record, CGunDP8Client* client, GunRecordContext* context,
                      unsigned long time);
// 0x100337b0: the transport records at the start of *Data (types below 1000) handled, *Data and
// *Size moved past them.
void __stdcall GunStripTransportRecords(const unsigned char** data, unsigned long* size, CGunDP8Client* client,
                                        GunRecordContext* context, unsigned long time);

// The transport clock (.data 0x10075470..0x10075497): seconds from QueryPerformanceCounter,
// pulled back towards timeGetTime() when the two drift apart by more than half a second.
struct GunTransportClock
{
    LARGE_INTEGER frequency;   // 0x10075470
    LARGE_INTEGER base;        // 0x10075478
    double offset;             // 0x10075480
    DWORD lastTick;            // 0x10075488 timeGetTime() of the last check
    double last;               // 0x10075490 the clock at the last check
};

extern GunTransportClock g_GunTransportClock;

// 0x100332a0 (run by the static initialiser 0x10033290 when the library loads).
void GunClockInit();
// The clock's value (inline in 0x100309b0 twice): when more than a second passed since the last
// check, the drift against timeGetTime() is measured and, beyond half a second, taken out of the
// offset and the counter base read again.
double GunClockNow();

// 0x10033480: Size bytes of Message and the blocks its Count pointer fields point to, copied into
// one allocator block; the pointer fields of Message itself (DirectPlay's structure) are first
// set to the copies' places in the block. Null when the block cannot be allocated.
struct GunMessagePiece
{
    void** field;              // the pointer field in Message
    unsigned long size;        // bytes it points to
};
void* __stdcall GunCopyDpnMessage(const void* message, unsigned long size, GunMessagePiece* pieces, int count,
                                  CGunAllocator* allocator);

// 0x10033620: posts a TERMINATE_SESSION with result 0x80158650 to Queue (kind 50001, the message
// copied by the queue).
void __stdcall GunPostTerminateSession(CGunEventQueue* queue);

// The client's endpoint list (+0x1c): a VC6 std::list of endpoints (one allocator byte, the
// sentinel node, the size), which the original writes out inline. The client creates and
// destroys it explicitly at the original's points (Init in its constructor, DeleteAll and
// Destroy in its destructor); the list has no constructor or destructor of its own.
struct GunEndpointNode
{
    GunEndpointNode* next;
    GunEndpointNode* prev;
    class CGunClientEndpoint* endpoint;
};

class GunEndpointList
{
public:
    // 0x1002f8a2..0x1002f8c3: the allocator byte, a sentinel (a 12-byte block of operator new,
    // not tested for null) linked to itself, size 0.
    void Init(unsigned char allocator);
    // 0x1002f920..: until the list is empty, the first node's endpoint is deleted (when not
    // null) and the node unlinked.
    void DeleteAll();
    // The nodes left unlinked front first, then the sentinel freed; head null, size 0.
    void Destroy();
    // A node for Endpoint behind the last node (or linked to itself when the sentinel has no
    // predecessor); a 12-byte block of operator new, not tested for null.
    void PushBack(class CGunClientEndpoint* endpoint);
    // Unlinks Node, frees it and counts it off.
    void Unlink(GunEndpointNode* node);

    GunEndpointNode* GetHead() const { return m_Head; }
    // The first node's endpoint (the sentinel's own field for an empty list).
    class CGunClientEndpoint* FrontEndpoint() const { return m_Head->next->endpoint; }

private:
    unsigned char m_Allocator;   // +0x00 the list's allocator object (empty)
    GunEndpointNode* m_Head;     // +0x04
    unsigned long m_Size;        // +0x08
};

// 0x10033680: a new endpoint (Sender, Owner, Allocator) at the end of List; *Out (when given) its
// send interface. E_OUTOFMEMORY when the endpoint cannot be allocated.
HRESULT __stdcall GunAddEndpoint(CGunEndpoint** out, GunEndpointList* list, class CGunDP8Sender* sender,
                                 unsigned long owner, CGunAllocator* allocator);
// 0x10033750: unlinks and frees the node of Endpoint (the sentinel itself when no node holds it),
// then deletes the endpoint. No path of the library calls it.
void __stdcall GunRemoveEndpoint(CGunEndpoint* endpoint, GunEndpointList* list);

// 0x10033890: one event-log entry from Source (RegisterEventSourceA on this computer), its type
// from the HRESULT's severity, the two strings First and Second.
void __stdcall GunReportEventA(const char* source, DWORD eventID, const char* first, const char* second);

// 0x100333f0: the IPv4 bytes and the port of a DirectPlay address ("hostname" in dotted form,
// "port"), into Out[0..3] and the word at Out + 4.
HRESULT __stdcall GunAddressToHostPort(struct IDirectPlay8Address* address, GunHostPort* out);
// 0x100332f0: "%d.%d.%d.%d" read with swscanf into four bytes (0 for missing parts).
void __stdcall GunParseIPv4W(const wchar_t* text, unsigned char* out);
