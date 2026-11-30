// The transport's shared pieces: transport records and the record reader, the transport clock,
// the copy of a DirectPlay message, the synthetic end of session, the endpoint list, the event
// log writer and the address reader.
//
// Retail: gundll.dll, 0x10033230..0x100338ef, 0x10034340..0x100343df.

#include "GunNetShared.h"

#include "GunMemory.h"
#include "GunNetAllocator.h"
#include "GunNetClient.h"
#include "GunNetEndpoint.h"
#include "GunNetQueue.h"
#include "dplay8_min.h"
#include "gun_api.h"

#include <mmsystem.h>

#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <new>

FGunTransportClock GGunTransportClock;

namespace
{
    // 0x10033290: the CRT static initialiser that runs GunClockInit when the library loads.
    struct FGunClockInitializer
    {
        FGunClockInitializer()
        {
            GunClockInit();
        }
    };

    FGunClockInitializer GGunClockInitializer;

    // The event-log types by HRESULT severity (.rdata 0x1004b11c): success, informational,
    // warning, error.
    const WORD GunEventTypes[4] = {EVENTLOG_SUCCESS, EVENTLOG_INFORMATION_TYPE, EVENTLOG_WARNING_TYPE,
                                   EVENTLOG_ERROR_TYPE};

    // The 16-bit offset of a record loop must move forward. Port: the original keeps going when
    // it does not (see the callers).
    bool IsProgress(unsigned long Offset, unsigned long Next)
    {
        return static_cast<unsigned short>(Next) > static_cast<unsigned short>(Offset);
    }
}

// 0x10033230
unsigned long __stdcall GunHandleTransportRecord(const unsigned char* Record, CGunDP8Client* Client,
                                                 FGunRecordContext* Context, unsigned long Time)
{
    switch (*reinterpret_cast<const unsigned short*>(Record))
    {
    case 0:
        GunOnLatencyRecord(Record, Client, Context, Time);
        return 8;
    case 1:
    {
        const FGunClockRecord* const Clock = reinterpret_cast<const FGunClockRecord*>(Record);
        GunOnClockRecord(Clock, Client, Context, Time);
        return static_cast<unsigned short>(Clock->Length + Clock->Offset) + 8;
    }
    default:
        return 0;
    }
}

// 0x10033290 / 0x100332a0
void GunClockInit()
{
    GGunTransportClock.Offset = 0.0;
    GGunTransportClock.LastTick = timeGetTime();
    GGunTransportClock.Last = 0.0;
    QueryPerformanceFrequency(&GGunTransportClock.Frequency);
    QueryPerformanceCounter(&GGunTransportClock.Base);
}

// Inline in 0x100309b0 (0x100309e8..0x10030ad9, 0x10030af4..0x10030be5).
double GunClockNow()
{
    LARGE_INTEGER Counter;
    QueryPerformanceCounter(&Counter);
    double Now = static_cast<double>(Counter.QuadPart - GGunTransportClock.Base.QuadPart) /
                     static_cast<double>(GGunTransportClock.Frequency.QuadPart) +
                 GGunTransportClock.Offset;
    if (Now - GGunTransportClock.Last > 1.0)
    {
        const DWORD Tick = timeGetTime();
        const double Drift = (Now - GGunTransportClock.Last) -
                             static_cast<double>(static_cast<unsigned long long>(Tick - GGunTransportClock.LastTick)) * 0.001;
        if (Drift > 0.5 || Drift < -0.5)
        {
            GGunTransportClock.Offset = GGunTransportClock.Offset - Drift;
            Now = Now - Drift;
            QueryPerformanceFrequency(&GGunTransportClock.Frequency);
            QueryPerformanceCounter(&GGunTransportClock.Base);
        }
        GGunTransportClock.LastTick = Tick;
        GGunTransportClock.Last = Now;
    }
    return Now;
}

// 0x100332f0
void __stdcall GunParseIPv4W(const wchar_t* Text, unsigned char* Out)
{
    int Parts[4] = {0, 0, 0, 0};
    swscanf(Text, L"%d.%d.%d.%d", &Parts[0], &Parts[1], &Parts[2], &Parts[3]);
    Out[0] = static_cast<unsigned char>(Parts[0]);
    Out[1] = static_cast<unsigned char>(Parts[1]);
    Out[2] = static_cast<unsigned char>(Parts[2]);
    Out[3] = static_cast<unsigned char>(Parts[3]);
}

// 0x100333f0. The host name is read into 0x80 bytes; the port's read reuses the size and type
// variables the first read filled in.
HRESULT __stdcall GunAddressToHostPort(IDirectPlay8Address* Address, unsigned char* Out)
{
    wchar_t HostName[0x40];
    DWORD Size = sizeof(HostName);
    DWORD Type = DPNA_DATATYPE_STRING;
    DWORD Port;
    DWORD PortSize = 4;
    HRESULT Result = Address->GetComponentByName(L"hostname", HostName, &Size, &Type);
    if (Result < 0)
        return Result;
    GunParseIPv4W(HostName, Out);
    Result = Address->GetComponentByName(L"port", &Port, &PortSize, &Type);
    if (Result >= 0)
        *reinterpret_cast<unsigned short*>(Out + 4) = static_cast<unsigned short>(Port);
    return Result;
}

// 0x10033480. The source pointers are read before any field is changed; a field whose pointer is
// null keeps it and takes no room.
void* __stdcall GunCopyDpnMessage(const void* Message, unsigned long Size, FGunMessagePiece* Pieces, int Count,
                                  CGunAllocator* Allocator)
{
    void** const Sources = static_cast<void**>(_alloca((Count * 4 + 3) & ~3));
    unsigned long Total = Size;
    for (int Index = 0; Index < Count; ++Index)
        Total += Pieces[Index].Size;
    for (int Index = 0; Index < Count; ++Index)
        Sources[Index] = *Pieces[Index].Field;
    unsigned char* const Block = static_cast<unsigned char*>(Allocator->Alloc(Total));
    if (Block == nullptr)
        return nullptr;
    unsigned long Place = Size;
    for (int Index = 0; Index < Count; ++Index)
    {
        if (Sources[Index] != nullptr)
        {
            *Pieces[Index].Field = Block + Place;
            Place += Pieces[Index].Size;
        }
    }
    std::memcpy(Block, Message, Size);
    unsigned long At = Size;
    for (int Index = 0; Index < Count; ++Index)
    {
        std::memcpy(Block + At, Sources[Index], Pieces[Index].Size);
        At += Pieces[Index].Size;
    }
    return Block;
}

// 0x10033620
void __stdcall GunPostTerminateSession(CGunEventQueue* Queue)
{
    DPNMSG_TERMINATE_SESSION Message;
    Message.dwSize = sizeof(DPNMSG_TERMINATE_SESSION);
    Message.hResultCode = static_cast<HRESULT>(0x80158650);
    Message.pvTerminateData = nullptr;
    Message.dwTerminateDataSize = 0;
    Gun2::GUNQueueMessage Item;
    Item.Field_0x00 = 0;
    Item.Kind = GunTransport_Message;
    Item.Field_0x08 = DPN_MSGID_TERMINATE_SESSION;
    Item.Size = sizeof(DPNMSG_TERMINATE_SESSION);
    Item.Body = reinterpret_cast<Gun2::GUNMessage*>(&Message);
    Queue->Post(&Item);
}

// 0x10033680. The node is a 12-byte block of operator new, not tested for null; it goes behind
// the last node (or links to itself when the sentinel has no predecessor).
HRESULT __stdcall GunAddEndpoint(CGunEndpoint** Out, FGunEndpointList* List, CGunDP8Sender* Sender,
                                 unsigned long Owner, CGunAllocator* Allocator)
{
    CGunClientEndpoint* const Endpoint = new (std::nothrow) CGunClientEndpoint(Sender, Owner, Allocator);
    if (Endpoint == nullptr)
        return E_OUTOFMEMORY;
    FGunEndpointNode* const Head = List->Head;
    FGunEndpointNode* const Last = Head->Prev;
    FGunEndpointNode* const Node = static_cast<FGunEndpointNode*>(GunAlloc(sizeof(FGunEndpointNode)));
    Node->Next = Head;
    Node->Prev = Last != nullptr ? Last : Node;
    Head->Prev = Node;
    Node->Prev->Next = Node;
    Node->Endpoint = Endpoint;
    ++List->Size;
    if (Out != nullptr)
        *Out = static_cast<CGunEndpoint*>(Endpoint);
    return S_OK;
}

// 0x10033750
void __stdcall GunRemoveEndpoint(CGunEndpoint* Endpoint, FGunEndpointList* List)
{
    FGunEndpointNode* const Head = List->Head;
    FGunEndpointNode* Node = Head->Next;
    while (Node != Head)
    {
        CGunEndpoint* const Interface = Node->Endpoint != nullptr ? static_cast<CGunEndpoint*>(Node->Endpoint) : nullptr;
        if (Interface == Endpoint)
            break;
        Node = Node->Next;
    }
    Node->Prev->Next = Node->Next;
    Node->Next->Prev = Node->Prev;
    GunFree(Node);
    --List->Size;
    if (Endpoint != nullptr)
        delete static_cast<CGunClientEndpoint*>(Endpoint);
}

// 0x100337b0. The loop stops at the first record of a type of 1000 or above, or when the 16-bit
// offset reaches *Size.
void __stdcall GunStripTransportRecords(const unsigned char** Data, unsigned long* Size, CGunDP8Client* Client,
                                        FGunRecordContext* Context, unsigned long Time)
{
    unsigned long Offset = 0;
    bool bAll = false;
    if (*Size > 0)
    {
        unsigned long Low = 0;
        do
        {
            const unsigned char* const Record = *Data + Low;
            if (*reinterpret_cast<const unsigned short*>(Record) > 999)
                break;
            const unsigned long Next = Offset + GunHandleTransportRecord(Record, Client, Context, Time);
            // The original (0x100337ee) keeps going when the 16-bit offset does not move forward
            // (a record of a type from 2 to 999, or a clock record whose lengths add up to
            // 0xfff8): the loop never ends. The port takes the rest of the data as consumed.
            if (!IsProgress(Offset, Next))
            {
                bAll = true;
                break;
            }
            Offset = Next;
            Low = static_cast<unsigned short>(Offset);
        } while (Low < *Size);
    }
    unsigned long Taken = static_cast<unsigned short>(Offset);
    // The original subtracts the 16-bit offset from *Size even when the last record claimed more
    // than the data holds (0x10033804); the size then wraps and the glue's reader reads past the
    // data. The port takes the data as consumed then.
    if (bAll || Taken > *Size)
        Taken = *Size;
    *Data += Taken;
    *Size -= Taken;
}

// 0x10033810
void GunOnLatencyRecord(const unsigned char* Record, CGunDP8Client* Client, FGunRecordContext* Context,
                        unsigned long Time)
{
    (void)Client;
    const DWORD Now = timeGetTime();
    const unsigned long Value = *reinterpret_cast<const unsigned long*>(Record + 4) - Time + Now;
    if (Context->Kind == 0)
        Context->Client->OnLatencyProbe(Value);
    // Kind 2 (the peer transport, 0x100362d0) is not rebuilt (R1).
}

// 0x10033860
void GunOnClockRecord(const FGunClockRecord* Record, CGunDP8Client* Client, FGunRecordContext* Context,
                      unsigned long Time)
{
    (void)Client;
    (void)Time;
    if (Context->Kind == 0)
        Context->Client->OnClockRecord(Record);
    // Kind 2 (the peer transport, 0x10036900) is not rebuilt (R1).
}

// 0x10033890
void __stdcall GunReportEventA(const char* Source, DWORD EventId, const char* First, const char* Second)
{
    const HANDLE EventLog = RegisterEventSourceA(nullptr, Source);
    if (EventLog == nullptr)
        return;
    const char* Strings[2] = {First, Second};
    ReportEventA(EventLog, GunEventTypes[EventId >> 30], 0, EventId, nullptr, 2, 0, Strings, nullptr);
    DeregisterEventSource(EventLog);
}

// 0x10034340
CGunRecordReader::CGunRecordReader(const unsigned char* NewData, unsigned long NewSize, FGunRecordContext* NewContext,
                                   CGunDP8Client* NewClient)
{
    Data = NewData;
    Size = NewSize;
    Context = NewContext;
    Client = NewClient;
}

// 0x10034370
void __stdcall CGunRecordReader::Dispatch(CGunRecordSink* Sink, unsigned long Time)
{
    unsigned long Offset = 0;
    if (Size == 0)
        return;
    unsigned long Low = 0;
    do
    {
        const unsigned char* const Record = Data + Low;
        unsigned long Taken;
        if (*reinterpret_cast<const unsigned short*>(Record) <= 999)
            Taken = GunHandleTransportRecord(Record, Client, Context, Time);
        else
            Taken = Sink->OnRecord(Record, Client, Context,
                                   static_cast<unsigned short>(static_cast<unsigned short>(Size) - static_cast<unsigned short>(Offset)),
                                   Time);
        // The original (0x100343c6) keeps going when the 16-bit offset does not move forward; the
        // loop then never ends. The port stops there.
        if (!IsProgress(Offset, Offset + Taken))
            break;
        Offset += Taken;
        Low = static_cast<unsigned short>(Offset);
    } while (Low < Size);
}
