// Pieces the DirectPlay transport classes share: the transport records at the start of received
// data, the record reader, the transport clock, the copy of a DirectPlay message into one
// allocator block, the synthetic end of session, the endpoint list and the event log writer.
//
// Received data is a sequence of records, each starting with a little-endian 16-bit type: types
// below 1000 belong to the transport (0: a latency probe, 8 bytes; 1: a clock record, an 8-byte
// head {type, state byte at +2, 16-bit offset at +4, 16-bit length at +6} and its data), any
// other type is application data that runs to the end of the buffer.
//
// Retail: gundll.dll.

#pragma once

#include <windows.h>

#include <cstddef>

class CGunAllocator;
class CGunDP8Client;
class CGunEventQueue;
class CGunEndpoint;
struct GunHostPort;

// GunRecordContext::Kind: the transport whose records the handler gets.
enum GunRecordContextKind : unsigned long
{
    GUN_RECORD_CONTEXT_CLIENT = 0, // CGunDP8Client
    GUN_RECORD_CONTEXT_PEER = 2,   // the peer transport (not rebuilt)
};

// The context a record handler gets; the client holds one.
struct GunRecordContext
{
    GunRecordContextKind Kind;
    CGunDP8Client* Client;     // the transport that received the record
};

// The type word at the head of a transport record (GunHandleTransportRecord).
enum GunTransportRecordType : unsigned short
{
    GUN_RECORD_LATENCY = 0,
    GUN_RECORD_CLOCK = 1,
};

// GunClockRecord::Phase: the half of a clock measurement.
enum GunClockPhase : unsigned char
{
    GUN_CLOCK_FIRST_HALF = 1,  // the client notes the time
    GUN_CLOCK_SECOND_HALF = 2, // the client takes the time since then out of its clock offset
};

// A head of a clock record (type GUN_RECORD_CLOCK).
struct GunClockRecord
{
    unsigned short Type;       // +0x00 GUN_RECORD_CLOCK
    unsigned char Phase;       // +0x02 GunClockPhase
    unsigned char Field_0x03;
    unsigned short Offset;     // +0x04 bytes between the head and the data
    unsigned short Length;     // +0x06 bytes of data
};

static_assert(sizeof(GunClockRecord) == 8, "clock record head");

// The receiver of application records in reply data (an interface of the glue). Returns the
// bytes taken in its low 16 bits.
class CGunRecordSink
{
public:
    virtual unsigned long __stdcall OnRecord(const unsigned char* record, CGunDP8Client* client,
                                             GunRecordContext* context, unsigned long length,
                                             unsigned long time) = 0;
};

// A reader of records in a block of data, made for the data of a CONNECT_COMPLETE, an
// ENUM_HOSTS_RESPONSE or a clock record.
class CGunRecordReader
{
public:
    CGunRecordReader(const unsigned char* data, unsigned long size, GunRecordContext* context,
                     CGunDP8Client* client);

    // Hands every record to sink (types of 1000 and above, with the length
    // of the rest in 16 bits) or to GunHandleTransportRecord (the others), until the 16-bit
    // offset reaches m_Size.
    virtual void __stdcall Dispatch(CGunRecordSink* sink, unsigned long time);

private:
    const unsigned char* m_Data;
    unsigned long m_Size;
    GunRecordContext* m_Context;
    CGunDP8Client* m_Client;
};

// One transport record. Type 0: GunOnLatencyRecord, 8 bytes taken. Type 1:
// GunOnClockRecord, 8 + (Offset + Length in 16 bits) bytes taken. Other types: nothing done,
// 0 bytes taken.
unsigned long __stdcall GunHandleTransportRecord(const unsigned char* record, CGunDP8Client* client,
                                                 GunRecordContext* context, unsigned long time);
// The probe's 32-bit word 4 bytes into the record, minus time, plus timeGetTime() goes to the
// client (GUN_RECORD_CONTEXT_CLIENT) or the peer (GUN_RECORD_CONTEXT_PEER, not rebuilt).
void GunOnLatencyRecord(const unsigned char* record, CGunDP8Client* client, GunRecordContext* context,
                        unsigned long time);
// The record goes to the client (GUN_RECORD_CONTEXT_CLIENT) or the peer
// (GUN_RECORD_CONTEXT_PEER, not rebuilt).
void GunOnClockRecord(const GunClockRecord* record, CGunDP8Client* client, GunRecordContext* context,
                      unsigned long time);
// The transport records at the start of *data (types below 1000) handled, *data and
// *size moved past them.
void __stdcall GunStripTransportRecords(const unsigned char** data, unsigned long* size, CGunDP8Client* client,
                                        GunRecordContext* context, unsigned long time);

// The transport clock: seconds from QueryPerformanceCounter, pulled back towards timeGetTime()
// when the two drift apart by more than half a second.
struct GunTransportClock
{
    LARGE_INTEGER Frequency;
    LARGE_INTEGER Base;
    double Offset;
    DWORD LastTick;            // timeGetTime() of the last check
    double Last;               // the clock at the last check
};

extern GunTransportClock g_GunTransportClock;

// Starts the clock at zero; runs when the library loads.
void GunClockInit();
// The clock's value: when more than a second passed since the last
// check, the drift against timeGetTime() is measured and, beyond half a second, taken out of the
// offset and the counter base read again.
double GunClockNow();

// size bytes of message and the blocks its count pointer fields point to, copied into one
// allocator block; the pointer fields of message itself (DirectPlay's structure) are first set
// to the copies' places in the block. Null when the block cannot be allocated.
struct GunMessagePiece
{
    void** Field;              // the pointer field in the message
    unsigned long Size;        // bytes it points to
};
void* __stdcall GunCopyDpnMessage(const void* message, unsigned long size, GunMessagePiece* pieces, int count,
                                  CGunAllocator* allocator);

// Posts a TERMINATE_SESSION with result 0x80158650 to queue (kind GUN_TRANSPORT_MESSAGE, the
// message copied by the queue).
void __stdcall GunPostTerminateSession(CGunEventQueue* queue);

// The client's endpoint list: a VC6 std::list of endpoints (one allocator byte, the
// sentinel node, the size), which the original writes out inline. The client creates and
// destroys it explicitly at the original's points (Init in its constructor, DeleteAll and
// Destroy in its destructor); the list has no constructor or destructor of its own.
struct GunEndpointNode
{
    GunEndpointNode* Next;
    GunEndpointNode* Prev;
    class CGunClientEndpoint* Endpoint;
};

class GunEndpointList
{
public:
    // The allocator byte, a sentinel (a 12-byte block of operator new, not tested for null)
    // linked to itself, size 0.
    void Init(unsigned char allocator);
    // Until the list is empty, the first node's endpoint is deleted (when not null) and the
    // node unlinked.
    void DeleteAll();
    // The nodes left unlinked front first, then the sentinel freed; head null, size 0.
    void Destroy();
    // A node for endpoint behind the last node (or linked to itself when the sentinel has no
    // predecessor); a 12-byte block of operator new, not tested for null.
    void PushBack(class CGunClientEndpoint* endpoint);
    // Unlinks node, frees it and counts it off.
    void Unlink(GunEndpointNode* node);

    GunEndpointNode* GetHead() const { return m_Head; }
    // The first node's endpoint (the sentinel's own field for an empty list).
    class CGunClientEndpoint* FrontEndpoint() const { return m_Head->Next->Endpoint; }

private:
    unsigned char m_Allocator;   // the list's allocator object (empty)
    GunEndpointNode* m_Head;
    unsigned long m_Size;
};

// A new endpoint (sender, owner, allocator) at the end of list; *out (when given) its
// send interface. E_OUTOFMEMORY when the endpoint cannot be allocated.
HRESULT __stdcall GunAddEndpoint(CGunEndpoint** out, GunEndpointList* list, class CGunDP8Sender* sender,
                                 unsigned long owner, CGunAllocator* allocator);
// Unlinks and frees the node of endpoint (the sentinel itself when no node holds it),
// then deletes the endpoint. No path of the library calls it.
void __stdcall GunRemoveEndpoint(CGunEndpoint* endpoint, GunEndpointList* list);

// One event-log entry from source (RegisterEventSourceA on this computer), its type
// from the HRESULT's severity, the two strings first and second.
void __stdcall GunReportEventA(const char* source, DWORD eventID, const char* first, const char* second);

// The IPv4 bytes and the port of a DirectPlay address ("hostname" in dotted form,
// "port"), into out->Address and out->Port.
HRESULT __stdcall GunAddressToHostPort(struct IDirectPlay8Address* address, GunHostPort* out);
// "%d.%d.%d.%d" read with swscanf into four bytes (0 for missing parts).
void __stdcall GunParseIPv4W(const wchar_t* text, unsigned char* out);
