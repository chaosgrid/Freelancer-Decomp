// The endpoint: its send buffer in an allocator block, the append and the flush that hands the
// block to DirectPlay, and the setters and getters of its send interface.
//
// Retail: gundll.dll, CEndpoint (0x10033950..0x100340df).

#include "GunEndpoint.h"

#include "GunMemory.h"
#include "GunAllocator.h"
#include "GunDP8Client.h"
#include "SDK/DPlay8Min.h"

#include <cstring>

// Constants local to this file.
namespace
{
    // The header in front of a buffer's data (0x100339c0, 0x1002fb2e).
    constexpr unsigned long GUN_BUFFER_HEADER_SIZE = 0x0c;
    // The smallest buffer (0x100339d7).
    constexpr unsigned short GUN_BUFFER_MINIMUM = 0x578;
} // namespace

// Retail: 0x10033950
CGunEndpointBuffer::CGunEndpointBuffer(unsigned long newOwner, CGunAllocator* newAllocator)
{
    m_Owner = newOwner;
    m_Allocator = newAllocator;
    m_Data = nullptr;
    m_WritePosition = nullptr;
    m_Capacity = 0;
    newAllocator->AddRef();
}

// Retail: 0x100339a0
CGunEndpointBuffer::~CGunEndpointBuffer()
{
    if (m_Allocator != nullptr)
        m_Allocator->Release();
}

// Only the low 16 bits of Size count.
// Retail: 0x100339c0
HRESULT CGunEndpointBuffer::AllocBuffer(unsigned long size, unsigned char** newData)
{
    if (newData != nullptr)
        *newData = nullptr;
    unsigned short wanted = (unsigned short)size;
    if (wanted < GUN_BUFFER_MINIMUM)
        wanted = GUN_BUFFER_MINIMUM;
    const unsigned long total = (unsigned long)wanted + GUN_BUFFER_HEADER_SIZE;
    if (total >= 0x10000)
        return E_INVALIDARG;
    unsigned long* const block = static_cast<unsigned long*>(m_Allocator->Alloc(total));
    if (block != nullptr)
    {
        m_Capacity = wanted;
        block[0] = m_Owner;
        m_Data = reinterpret_cast<unsigned char*>(block) + GUN_BUFFER_HEADER_SIZE;
        m_WritePosition = m_Data;
        if (newData != nullptr)
            *newData = m_Data;
    }
    return block != nullptr ? S_OK : E_OUTOFMEMORY;
}

// The allocator's Realloc copies the old block whole into the new one.
// Retail: 0x10033a40
HRESULT CGunEndpointBuffer::GrowBuffer(unsigned long size, unsigned char** newData)
{
    if (newData != nullptr)
        *newData = nullptr;
    const unsigned short used = GetUsed();
    const unsigned short wanted = (unsigned short)size;
    const unsigned long total = (unsigned long)wanted + GUN_BUFFER_HEADER_SIZE;
    if (total >= 0x10000)
        return E_INVALIDARG;
    unsigned long* const block = static_cast<unsigned long*>(m_Allocator->Realloc(m_Data - GUN_BUFFER_HEADER_SIZE, total));
    if (block != nullptr)
    {
        block[0] = m_Owner;
        m_Data = reinterpret_cast<unsigned char*>(block) + GUN_BUFFER_HEADER_SIZE;
        m_Capacity = wanted;
        m_WritePosition = m_Data + used;
        if (newData != nullptr)
            *newData = m_Data;
    }
    return block != nullptr ? S_OK : E_OUTOFMEMORY;
}

// Retail: 0x10033ad0
unsigned char* CGunEndpointBuffer::GetBuffer()
{
    return m_Data;
}

// Retail: 0x10033ae0
void CGunEndpointBuffer::ResetBuffer()
{
    m_Data = nullptr;
    m_WritePosition = nullptr;
    m_Capacity = 0;
}

// Retail: 0x10033af0
void CGunEndpointBuffer::FreeBuffer()
{
    m_Allocator->Free(m_Data - GUN_BUFFER_HEADER_SIZE);
    ResetBuffer();
}

// A buffer is allocated for the first bytes (its size from the 16-bit length).
// Retail: 0x10033c10
HRESULT CGunEndpointBuffer::AppendBytes(unsigned char** written, const void* bytes, unsigned long length)
{
    HRESULT result = S_OK;
    unsigned char* position = nullptr;
    const unsigned short count = (unsigned short)length;
    if (count == 0)
    {
        result = E_FAIL;
    }
    else
    {
        if (GetBuffer() == nullptr)
        {
            const HRESULT allocResult = AllocBuffer(length, nullptr);
            if (allocResult < 0)
                return allocResult;
        }
        if (count > (unsigned short)GetFree())
        {
            result = E_FAIL;
        }
        else
        {
            position = m_WritePosition;
            std::memcpy(position, bytes, count);
            m_WritePosition += count;
        }
    }
    if (written != nullptr)
        *written = position;
    return result;
}

// Retail: 0x10033ca0
unsigned short CGunEndpointBuffer::GetCapacity()
{
    if (m_Data == nullptr)
        return GUN_BUFFER_MINIMUM;
    return m_Capacity;
}

// Retail: 0x10033cc0
unsigned short CGunEndpointBuffer::GetUsed()
{
    if (m_Data == nullptr)
        return 0;
    return (unsigned short)(reinterpret_cast<uintptr_t>(m_WritePosition) - reinterpret_cast<uintptr_t>(GetBuffer()));
}

// Retail: 0x10033ce0
unsigned long CGunEndpointBuffer::GetFree()
{
    const unsigned long used = GetUsed();
    return (unsigned long)GetCapacity() - used;
}

// Retail: 0x10033d00
CGunClientEndpoint::CGunClientEndpoint(CGunDP8Sender* newSender, unsigned long newOwner, CGunAllocator* newAllocator)
    : CGunEndpointBuffer(newOwner, newAllocator)
{
    m_Priority = GUN_PRIORITY_NORMAL;
    m_NoGuarantee = 1;
    m_Timeout = 0;
    m_AutoFlush = 0;
    m_CompletionFlag = 0;
    m_Sender = newSender;
}

// 0x10033e00 (deleting destructor) / 0x10033e20 (jump to 0x100339a0).
CGunClientEndpoint::~CGunClientEndpoint()
{
}

// The buffer descriptor is {used, data}; the send also gets the capacity (for the
// glue's pre-send hook), the time-out, the flags and the word +0x2c. The buffer is forgotten
// whatever the result: DirectPlay owns it on success, the client freed it on failure.
// Retail: 0x10033fd0
HRESULT CGunClientEndpoint::SendBuffer()
{
    DPN_BUFFER_DESC buffer;
    unsigned char* const bytes = GetBuffer();
    buffer.dwBufferSize = GetUsed();
    buffer.pBufferData = bytes;
    unsigned long flags = 1;
    if (m_Priority == GUN_PRIORITY_HIGH)
        flags = 0x81;
    else if (m_Priority == GUN_PRIORITY_LOW)
        flags = 0x41;
    if (m_NoGuarantee == 0)
        flags |= 8;
    HRESULT result = m_Sender->SendBuffer(this, &buffer, GetCapacity(), m_Timeout, flags, m_HeaderWord);
    if (result == DPNSUCCESS_PENDING)
        result = S_OK;
    ResetBuffer();
    return result;
}

// Retail: 0x10034060
HRESULT CGunClientEndpoint::GrowFor(unsigned long length, unsigned char** newData)
{
    const unsigned long wanted = (unsigned long)GetUsed() + (unsigned short)length;
    const long larger = (long)GetCapacity() * 3 / 2;
    if ((long)wanted > larger)
        return GrowBuffer((unsigned long)GetUsed() + (unsigned short)length, newData);
    return GrowBuffer((unsigned long)((long)GetCapacity() * 3 / 2), newData);
}

// The original appends a record built from pieces; no path of the library calls it
// on the client. R1: not rebuilt.
// Retail: 0x10033e30
HRESULT __stdcall CGunClientEndpoint::Slot_0x00(void* out, unsigned long arg2, unsigned long arg3, const void* pieces,
                                                int pieceCount)
{
    (void)out;
    (void)arg2;
    (void)arg3;
    (void)pieces;
    (void)pieceCount;
    return E_NOTIMPL;
}

// When the bytes do not fit, the buffer is flushed (auto flush) or grown, then the
// append is tried once more.
// Retail: 0x10033ed0
HRESULT __stdcall CGunClientEndpoint::Append(void* out, const void* bytes, unsigned long length)
{
    unsigned char** const written = static_cast<unsigned char**>(out);
    HRESULT result = AppendBytes(written, bytes, length);
    if (result >= 0)
        return result;

    if (m_AutoFlush != 0)
        result = SendBuffer();
    else
        result = GrowFor(length, nullptr);
    if (result >= 0)
        result = AppendBytes(written, bytes, length);
    return result;
}

// Retail: 0x10033d50
unsigned long __stdcall CGunClientEndpoint::Slot_0x08()
{
    return m_Owner;
}

// Retail: 0x10033d60
unsigned long __stdcall CGunClientEndpoint::GetCapacity()
{
    return CGunEndpointBuffer::GetCapacity();
}

// Retail: 0x10033d70
unsigned long __stdcall CGunClientEndpoint::GetUsed()
{
    return CGunEndpointBuffer::GetUsed();
}

// Retail: 0x10033d80
unsigned long __stdcall CGunClientEndpoint::GetFree()
{
    return CGunEndpointBuffer::GetFree();
}

// Retail: 0x10033f30
void __stdcall CGunClientEndpoint::SetPriority(unsigned long value)
{
    m_Priority = value;
}

// Retail: 0x10033d90
unsigned long __stdcall CGunClientEndpoint::GetPriority()
{
    return m_Priority;
}

// Retail: 0x10033f40
void __stdcall CGunClientEndpoint::SetNoGuarantee(unsigned long value)
{
    m_NoGuarantee = value;
}

// Retail: 0x10033da0
unsigned long __stdcall CGunClientEndpoint::GetNoGuarantee()
{
    return m_NoGuarantee;
}

// Retail: 0x10033f50
void __stdcall CGunClientEndpoint::SetTimeout(unsigned long value)
{
    m_Timeout = value;
}

// Retail: 0x10033db0
unsigned long __stdcall CGunClientEndpoint::GetTimeout()
{
    return m_Timeout;
}

// Retail: 0x10033dc0
void __stdcall CGunClientEndpoint::SetHeaderWord(unsigned long value)
{
    m_HeaderWord = value;
}

// Retail: 0x10033dd0
unsigned long __stdcall CGunClientEndpoint::GetHeaderWord()
{
    return m_HeaderWord;
}

// The flush only when bytes wait (16-bit test).
// Retail: 0x10033f60
HRESULT __stdcall CGunClientEndpoint::Flush()
{
    if ((unsigned short)GetUsed() == 0)
        return S_OK;
    return SendBuffer();
}

// Retail: 0x10033f90
HRESULT __stdcall CGunClientEndpoint::Discard()
{
    FreeBuffer();
    return S_OK;
}

// Retail: 0x10033fb0
void __stdcall CGunClientEndpoint::SetAutoFlush(unsigned long value)
{
    m_AutoFlush = value;
}

// Retail: 0x10033fc0
unsigned long __stdcall CGunClientEndpoint::GetAutoFlush()
{
    return m_AutoFlush;
}

// Retail: 0x10033de0
void __stdcall CGunClientEndpoint::SetCompletionFlag(unsigned char value)
{
    m_CompletionFlag = value;
}

// Retail: 0x10033df0
unsigned char __stdcall CGunClientEndpoint::GetCompletionFlag()
{
    return m_CompletionFlag;
}
