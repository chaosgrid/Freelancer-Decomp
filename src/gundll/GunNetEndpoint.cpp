// The endpoint: its send buffer in an allocator block, the append and the flush that hands the
// block to DirectPlay, and the setters and getters of its send interface.
//
// Retail: gundll.dll, CEndpoint (0x10033950..0x100340df).

#include "GunNetEndpoint.h"

#include "GunMemory.h"
#include "GunNetAllocator.h"
#include "GunNetClient.h"
#include "dplay8_min.h"

#include <cstring>

namespace
{
    // The header in front of a buffer's data (0x100339c0, 0x1002fb2e).
    constexpr unsigned long GunBufferHeaderSize = 0x0c;
    // The smallest buffer (0x100339d7).
    constexpr unsigned short GunBufferMinimum = 0x578;
}

// 0x10033950
CGunEndpointBuffer::CGunEndpointBuffer(unsigned long NewOwner, CGunAllocator* NewAllocator)
{
    Owner = NewOwner;
    Allocator = NewAllocator;
    Data = nullptr;
    WritePosition = nullptr;
    Capacity = 0;
    Pad_0x16 = 0;
    NewAllocator->AddRef();
}

// 0x100339a0
CGunEndpointBuffer::~CGunEndpointBuffer()
{
    if (Allocator != nullptr)
        Allocator->Release();
}

// 0x100339c0. Only the low 16 bits of Size count.
HRESULT CGunEndpointBuffer::AllocBuffer(unsigned long Size, unsigned char** NewData)
{
    if (NewData != nullptr)
        *NewData = nullptr;
    unsigned short Wanted = static_cast<unsigned short>(Size);
    if (Wanted < GunBufferMinimum)
        Wanted = GunBufferMinimum;
    const unsigned long Total = static_cast<unsigned long>(Wanted) + GunBufferHeaderSize;
    if (Total >= 0x10000)
        return E_INVALIDARG;
    unsigned long* const Block = static_cast<unsigned long*>(Allocator->Alloc(Total));
    if (Block != nullptr)
    {
        Capacity = Wanted;
        Block[0] = Owner;
        Data = reinterpret_cast<unsigned char*>(Block) + GunBufferHeaderSize;
        WritePosition = Data;
        if (NewData != nullptr)
            *NewData = Data;
    }
    return Block != nullptr ? S_OK : E_OUTOFMEMORY;
}

// 0x10033a40. The allocator's Realloc copies the old block whole into the new one.
HRESULT CGunEndpointBuffer::GrowBuffer(unsigned long Size, unsigned char** NewData)
{
    if (NewData != nullptr)
        *NewData = nullptr;
    const unsigned short Used = GetUsed();
    const unsigned short Wanted = static_cast<unsigned short>(Size);
    const unsigned long Total = static_cast<unsigned long>(Wanted) + GunBufferHeaderSize;
    if (Total >= 0x10000)
        return E_INVALIDARG;
    unsigned long* const Block = static_cast<unsigned long*>(Allocator->Realloc(Data - GunBufferHeaderSize, Total));
    if (Block != nullptr)
    {
        Block[0] = Owner;
        Data = reinterpret_cast<unsigned char*>(Block) + GunBufferHeaderSize;
        Capacity = Wanted;
        WritePosition = Data + Used;
        if (NewData != nullptr)
            *NewData = Data;
    }
    return Block != nullptr ? S_OK : E_OUTOFMEMORY;
}

// 0x10033ad0
unsigned char* CGunEndpointBuffer::GetBuffer()
{
    return Data;
}

// 0x10033ae0
void CGunEndpointBuffer::ResetBuffer()
{
    Data = nullptr;
    WritePosition = nullptr;
    Capacity = 0;
}

// 0x10033af0
void CGunEndpointBuffer::FreeBuffer()
{
    Allocator->Free(Data - GunBufferHeaderSize);
    ResetBuffer();
}

// 0x10033c10. A buffer is allocated for the first bytes (its size from the 16-bit length).
HRESULT CGunEndpointBuffer::AppendBytes(unsigned char** Written, const void* Bytes, unsigned long Length)
{
    HRESULT Result = S_OK;
    unsigned char* Position = nullptr;
    const unsigned short Count = static_cast<unsigned short>(Length);
    if (Count == 0)
    {
        Result = E_FAIL;
    }
    else
    {
        if (GetBuffer() == nullptr)
        {
            const HRESULT AllocResult = AllocBuffer(Length, nullptr);
            if (AllocResult < 0)
                return AllocResult;
        }
        if (Count > static_cast<unsigned short>(GetFree()))
        {
            Result = E_FAIL;
        }
        else
        {
            Position = WritePosition;
            std::memcpy(Position, Bytes, Count);
            WritePosition += Count;
        }
    }
    if (Written != nullptr)
        *Written = Position;
    return Result;
}

// 0x10033ca0
unsigned short CGunEndpointBuffer::GetCapacity()
{
    if (Data == nullptr)
        return GunBufferMinimum;
    return Capacity;
}

// 0x10033cc0
unsigned short CGunEndpointBuffer::GetUsed()
{
    if (Data == nullptr)
        return 0;
    return static_cast<unsigned short>(reinterpret_cast<uintptr_t>(WritePosition) - reinterpret_cast<uintptr_t>(GetBuffer()));
}

// 0x10033ce0
unsigned long CGunEndpointBuffer::GetFree()
{
    const unsigned long Used = GetUsed();
    return static_cast<unsigned long>(GetCapacity()) - Used;
}

// 0x10033d00
CGunClientEndpoint::CGunClientEndpoint(CGunDP8Sender* NewSender, unsigned long NewOwner, CGunAllocator* NewAllocator)
    : CGunEndpointBuffer(NewOwner, NewAllocator)
{
    Priority = 1;
    NoGuarantee = 1;
    Timeout = 0;
    AutoFlush = 0;
    CompletionFlag = 0;
    Sender = NewSender;
}

// 0x10033e00 (deleting destructor) / 0x10033e20 (jump to 0x100339a0).
CGunClientEndpoint::~CGunClientEndpoint()
{
}

// 0x10033fd0. The buffer descriptor is {used, data}; the send also gets the capacity (for the
// glue's pre-send hook), the time-out, the flags and the word +0x2c. The buffer is forgotten
// whatever the result: DirectPlay owns it on success, the client freed it on failure.
HRESULT CGunClientEndpoint::SendBuffer()
{
    DPN_BUFFER_DESC Buffer;
    unsigned char* const Bytes = GetBuffer();
    Buffer.dwBufferSize = GetUsed();
    Buffer.pBufferData = Bytes;
    unsigned long Flags = 1;
    if (Priority == 2)
        Flags = 0x81;
    else if (Priority == 0)
        Flags = 0x41;
    if (NoGuarantee == 0)
        Flags |= 8;
    HRESULT Result = Sender->SendBuffer(this, &Buffer, GetCapacity(), Timeout, Flags, HeaderWord);
    if (Result == DPNSUCCESS_PENDING)
        Result = S_OK;
    ResetBuffer();
    return Result;
}

// 0x10034060
HRESULT CGunClientEndpoint::GrowFor(unsigned long Length, unsigned char** NewData)
{
    const unsigned long Wanted = static_cast<unsigned long>(GetUsed()) + static_cast<unsigned short>(Length);
    const long Larger = static_cast<long>(GetCapacity()) * 3 / 2;
    if (static_cast<long>(Wanted) > Larger)
        return GrowBuffer(static_cast<unsigned long>(GetUsed()) + static_cast<unsigned short>(Length), NewData);
    return GrowBuffer(static_cast<unsigned long>(static_cast<long>(GetCapacity()) * 3 / 2), NewData);
}

// 0x10033e30: the original appends a record built from pieces; no path of the library calls it
// on the client. R1: not rebuilt.
HRESULT __stdcall CGunClientEndpoint::Slot_0x00(void* Out, unsigned long Arg2, unsigned long Arg3, const void* Pieces,
                                                int PieceCount)
{
    (void)Out;
    (void)Arg2;
    (void)Arg3;
    (void)Pieces;
    (void)PieceCount;
    return E_NOTIMPL;
}

// 0x10033ed0. When the bytes do not fit, the buffer is flushed (auto flush) or grown, then the
// append is tried once more.
HRESULT __stdcall CGunClientEndpoint::Append(void* Out, const void* Bytes, unsigned long Length)
{
    unsigned char** const Written = static_cast<unsigned char**>(Out);
    HRESULT Result = AppendBytes(Written, Bytes, Length);
    if (Result < 0)
    {
        if (AutoFlush != 0)
            Result = SendBuffer();
        else
            Result = GrowFor(Length, nullptr);
        if (Result >= 0)
            Result = AppendBytes(Written, Bytes, Length);
    }
    return Result;
}

// 0x10033d50
unsigned long __stdcall CGunClientEndpoint::Slot_0x08()
{
    return Owner;
}

// 0x10033d60
unsigned long __stdcall CGunClientEndpoint::GetCapacity()
{
    return CGunEndpointBuffer::GetCapacity();
}

// 0x10033d70
unsigned long __stdcall CGunClientEndpoint::GetUsed()
{
    return CGunEndpointBuffer::GetUsed();
}

// 0x10033d80
unsigned long __stdcall CGunClientEndpoint::GetFree()
{
    return CGunEndpointBuffer::GetFree();
}

// 0x10033f30
void __stdcall CGunClientEndpoint::SetField_0x08(unsigned long Value)
{
    Priority = Value;
}

// 0x10033d90
unsigned long __stdcall CGunClientEndpoint::GetField_0x08()
{
    return Priority;
}

// 0x10033f40
void __stdcall CGunClientEndpoint::SetField_0x0c(unsigned long Value)
{
    NoGuarantee = Value;
}

// 0x10033da0
unsigned long __stdcall CGunClientEndpoint::GetField_0x0c()
{
    return NoGuarantee;
}

// 0x10033f50
void __stdcall CGunClientEndpoint::SetField_0x10(unsigned long Value)
{
    Timeout = Value;
}

// 0x10033db0
unsigned long __stdcall CGunClientEndpoint::GetField_0x10()
{
    return Timeout;
}

// 0x10033dc0
void __stdcall CGunClientEndpoint::SetField_0x14(unsigned long Value)
{
    HeaderWord = Value;
}

// 0x10033dd0
unsigned long __stdcall CGunClientEndpoint::GetField_0x14()
{
    return HeaderWord;
}

// 0x10033f60: the flush only when bytes wait (16-bit test).
HRESULT __stdcall CGunClientEndpoint::Flush()
{
    if (static_cast<unsigned short>(GetUsed()) == 0)
        return S_OK;
    return SendBuffer();
}

// 0x10033f90
HRESULT __stdcall CGunClientEndpoint::Discard()
{
    FreeBuffer();
    return S_OK;
}

// 0x10033fb0
void __stdcall CGunClientEndpoint::SetAutoFlush(unsigned long Value)
{
    AutoFlush = Value;
}

// 0x10033fc0
unsigned long __stdcall CGunClientEndpoint::GetAutoFlush()
{
    return AutoFlush;
}

// 0x10033de0
void __stdcall CGunClientEndpoint::SetCompletionFlag(unsigned char Value)
{
    CompletionFlag = Value;
}

// 0x10033df0
unsigned char __stdcall CGunClientEndpoint::GetCompletionFlag()
{
    return CompletionFlag;
}
