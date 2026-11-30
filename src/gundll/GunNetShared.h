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

// The context a record handler gets (the client's +0x3c): Kind 0 for the client, 2 for the peer
// transport.
struct FGunRecordContext
{
    unsigned long Kind;        // +0x00
    CGunDP8Client* Client;     // +0x04 the transport that received the record
};

// A head of a clock record (type 1).
struct FGunClockRecord
{
    unsigned short Type;       // +0x00 1
    unsigned char Field_0x02;  // +0x02 1 the first half of a measurement, 2 the second
    unsigned char Field_0x03;
    unsigned short Offset;     // +0x04 bytes between the head and the data
    unsigned short Length;     // +0x06 bytes of data
};

static_assert(sizeof(FGunClockRecord) == 8, "clock record head");

// The receiver of application records in reply data (the glue's interface at +0x18, vtable
// 0x1004953c): slot 0, RET 0x18. Returns the bytes taken in its low 16 bits.
class CGunRecordSink
{
public:
    virtual unsigned long __stdcall OnRecord(const unsigned char* Record, CGunDP8Client* Client,
                                             FGunRecordContext* Context, unsigned long Length,
                                             unsigned long Time) = 0;
};

// A reader of records in a block of data (0x14 bytes, vtable 0x1004b21c), made for the data of a
// CONNECT_COMPLETE, an ENUM_HOSTS_RESPONSE or a clock record.
class CGunRecordReader
{
public:
    // 0x10034340
    CGunRecordReader(const unsigned char* Data, unsigned long Size, FGunRecordContext* Context,
                     CGunDP8Client* Client);

    // Slot 0, 0x10034370: hands every record to Sink (types of 1000 and above, with the length
    // of the rest in 16 bits) or to GunHandleTransportRecord (the others), until the 16-bit
    // offset reaches Size.
    virtual void __stdcall Dispatch(CGunRecordSink* Sink, unsigned long Time);

    const unsigned char* Data;     // +0x04
    unsigned long Size;            // +0x08
    FGunRecordContext* Context;    // +0x0c
    CGunDP8Client* Client;         // +0x10
};

static_assert(sizeof(CGunRecordReader) == 0x14, "CGunRecordReader footprint");

// 0x10033230: one transport record. Type 0: GunOnLatencyRecord, 8 bytes taken. Type 1:
// GunOnClockRecord, 8 + (Offset + Length in 16 bits) bytes taken. Other types: nothing done,
// 0 bytes taken.
unsigned long __stdcall GunHandleTransportRecord(const unsigned char* Record, CGunDP8Client* Client,
                                                 FGunRecordContext* Context, unsigned long Time);
// 0x10033810 (__thiscall on the record): the probe's word at +4 minus Time plus timeGetTime()
// goes to the client (Kind 0, 0x100308f0) or the peer (Kind 2, 0x100362d0, not rebuilt).
void GunOnLatencyRecord(const unsigned char* Record, CGunDP8Client* Client, FGunRecordContext* Context,
                        unsigned long Time);
// 0x10033860 (__thiscall on the record): the record goes to the client (Kind 0, 0x100309b0) or
// the peer (Kind 2, 0x10036900, not rebuilt).
void GunOnClockRecord(const FGunClockRecord* Record, CGunDP8Client* Client, FGunRecordContext* Context,
                      unsigned long Time);
// 0x100337b0: the transport records at the start of *Data (types below 1000) handled, *Data and
// *Size moved past them.
void __stdcall GunStripTransportRecords(const unsigned char** Data, unsigned long* Size, CGunDP8Client* Client,
                                        FGunRecordContext* Context, unsigned long Time);

// The transport clock (.data 0x10075470..0x10075497): seconds from QueryPerformanceCounter,
// pulled back towards timeGetTime() when the two drift apart by more than half a second.
struct FGunTransportClock
{
    LARGE_INTEGER Frequency;   // 0x10075470
    LARGE_INTEGER Base;        // 0x10075478
    double Offset;             // 0x10075480
    DWORD LastTick;            // 0x10075488 timeGetTime() of the last check
    DWORD Pad;
    double Last;               // 0x10075490 the clock at the last check
};

extern FGunTransportClock GGunTransportClock;

// 0x100332a0 (run by the static initialiser 0x10033290 when the library loads).
void GunClockInit();
// The clock's value (inline in 0x100309b0 twice): when more than a second passed since the last
// check, the drift against timeGetTime() is measured and, beyond half a second, taken out of the
// offset and the counter base read again.
double GunClockNow();

// 0x10033480: Size bytes of Message and the blocks its Count pointer fields point to, copied into
// one allocator block; the pointer fields of Message itself (DirectPlay's structure) are first
// set to the copies' places in the block. Null when the block cannot be allocated.
struct FGunMessagePiece
{
    void** Field;              // the pointer field in Message
    unsigned long Size;        // bytes it points to
};
void* __stdcall GunCopyDpnMessage(const void* Message, unsigned long Size, FGunMessagePiece* Pieces, int Count,
                                  CGunAllocator* Allocator);

// 0x10033620: posts a TERMINATE_SESSION with result 0x80158650 to Queue (kind 50001, the message
// copied by the queue).
void __stdcall GunPostTerminateSession(CGunEventQueue* Queue);

// The client's endpoint list (+0x1c): a VC6 std::list of endpoints (one allocator byte, the
// sentinel node, the size).
struct FGunEndpointNode
{
    FGunEndpointNode* Next;
    FGunEndpointNode* Prev;
    class CGunClientEndpoint* Endpoint;
};

struct FGunEndpointList
{
    unsigned char Allocator;   // +0x00 the list's allocator object (empty)
    unsigned char Pad[3];
    FGunEndpointNode* Head;    // +0x04
    unsigned long Size;        // +0x08
};

// 0x10033680: a new endpoint (Sender, Owner, Allocator) at the end of List; *Out (when given) its
// send interface. E_OUTOFMEMORY when the endpoint cannot be allocated.
HRESULT __stdcall GunAddEndpoint(CGunEndpoint** Out, FGunEndpointList* List, class CGunDP8Sender* Sender,
                                 unsigned long Owner, CGunAllocator* Allocator);
// 0x10033750: unlinks and frees the node of Endpoint (the sentinel itself when no node holds it),
// then deletes the endpoint. No path of the library calls it.
void __stdcall GunRemoveEndpoint(CGunEndpoint* Endpoint, FGunEndpointList* List);

// 0x10033890: one event-log entry from Source (RegisterEventSourceA on this computer), its type
// from the HRESULT's severity, the two strings First and Second.
void __stdcall GunReportEventA(const char* Source, DWORD EventId, const char* First, const char* Second);

// 0x100333f0: the IPv4 bytes and the port of a DirectPlay address ("hostname" in dotted form,
// "port"), into Out[0..3] and the word at Out + 4.
HRESULT __stdcall GunAddressToHostPort(struct IDirectPlay8Address* Address, unsigned char* Out);
// 0x100332f0: "%d.%d.%d.%d" read with swscanf into four bytes (0 for missing parts).
void __stdcall GunParseIPv4W(const wchar_t* Text, unsigned char* Out);
