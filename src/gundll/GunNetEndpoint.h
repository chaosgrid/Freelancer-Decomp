// A transport endpoint: the send buffer of one remote player (for the client: the server) and its
// send interface, a vtable of twenty __stdcall slots (append, sizes, send options, flush).
//
// The sink appends a message's bytes and flushes them at once, which gives one m_DirectPlay send
// per message. The buffer is one allocator block of a 0xc-byte header {owner word, a word the
// send stores, the send-complete flag} and at least 0x578 data bytes; its sizes are 16-bit, so a
// buffer holds at most 0xfff3 bytes. The flush hands the block to m_DirectPlay (DPNSEND_NOCOPY),
// which keeps it until DPN_MSGID_SEND_COMPLETE frees it.
//
// Retail: gundll.dll, CEndpoint (0x10033950..0x100340df; send interface vtable 0x1004b130).

#pragma once

#include <windows.h>

#include <cstddef>

class CGunAllocator;
class CGunDP8Sender;

class CGunEndpoint
{
public:
    // +0x00 0x10033e30 (RET 0x18): appends a record; not reached from the client's paths.
    virtual HRESULT __stdcall Slot_0x00(void* out, unsigned long arg2, unsigned long arg3, const void* pieces,
                                        int pieceCount) = 0;
    // +0x04 0x10033ed0: appends Length bytes of Data to the send buffer, growing it or flushing
    // first when they do not fit. Out is passed on to the buffer's append (0x10033c10).
    virtual HRESULT __stdcall Append(void* out, const void* data, unsigned long length) = 0;
    // +0x08 0x10033d50: the word 0x14 bytes before the interface.
    virtual unsigned long __stdcall Slot_0x08() = 0;
    // +0x0c 0x10033d60 (0x10033ca0)
    virtual unsigned long __stdcall GetCapacity() = 0;
    // +0x10 0x10033d70 (0x10033cc0): bytes waiting in the send buffer.
    virtual unsigned long __stdcall GetUsed() = 0;
    // +0x14 0x10033d80 (0x10033ce0)
    virtual unsigned long __stdcall GetFree() = 0;
    // Setters and getters of four words of the interface, read by the flush 0x10033fd0: +0x08
    // chooses the send priority (0x10033fed), +0x0c nonzero drops DPNSEND_GUARANTEED
    // (0x10034012), +0x10 and +0x14 are passed to the send (0x10034028, 0x1003401c).
    // +0x18 0x10033f30 / +0x1c 0x10033d90
    virtual void __stdcall SetField_0x08(unsigned long value) = 0;
    virtual unsigned long __stdcall GetField_0x08() = 0;
    // +0x20 0x10033f40 / +0x24 0x10033da0
    virtual void __stdcall SetField_0x0c(unsigned long value) = 0;
    virtual unsigned long __stdcall GetField_0x0c() = 0;
    // +0x28 0x10033f50 / +0x2c 0x10033db0
    virtual void __stdcall SetField_0x10(unsigned long value) = 0;
    virtual unsigned long __stdcall GetField_0x10() = 0;
    // +0x30 0x10033dc0 / +0x34 0x10033dd0
    virtual void __stdcall SetField_0x14(unsigned long value) = 0;
    virtual unsigned long __stdcall GetField_0x14() = 0;
    // +0x38 0x10033f60: sends what the buffer holds; S_OK (0) when it is empty.
    virtual HRESULT __stdcall Flush() = 0;
    // +0x3c 0x10033f90: frees the buffer unsent. S_OK.
    virtual HRESULT __stdcall Discard() = 0;
    // +0x40 0x10033fb0 / +0x44 0x10033fc0: nonzero makes Append flush a full buffer instead of
    // growing it.
    virtual void __stdcall SetAutoFlush(unsigned long value) = 0;
    virtual unsigned long __stdcall GetAutoFlush() = 0;
    // +0x48 0x10033de0 / +0x4c 0x10033df0: a byte the flush copies into the buffer's header;
    // nonzero makes the m_DirectPlay handler queue the send's completion instead of freeing the
    // buffer at once (0x10030dd7).
    virtual void __stdcall SetCompletionFlag(unsigned char value) = 0;
    virtual unsigned char __stdcall GetCompletionFlag() = 0;
};

// The buffer part of an endpoint (0x18 bytes, vtable 0x1004b12c: the deleting destructor).
class CGunEndpointBuffer
{
public:
    // 0x10033950: AddRefs Allocator.
    CGunEndpointBuffer(unsigned long owner, CGunAllocator* allocator);
    // 0x100339a0: releases the allocator; a buffer still held is not freed. The deleting
    // destructor is 0x10033980.
    virtual ~CGunEndpointBuffer();

    // 0x100339c0: a new buffer of max(Size, 0x578) bytes (16-bit) behind the 0xc-byte header,
    // whose first word is Owner. E_INVALIDARG when header and data reach 0x10000 bytes,
    // E_OUTOFMEMORY when the block cannot be allocated. *Data (when given) is the data start.
    HRESULT AllocBuffer(unsigned long size, unsigned char** data);
    // 0x10033a40: the buffer moved to a block of Size (16-bit) data bytes, its content kept.
    HRESULT GrowBuffer(unsigned long size, unsigned char** data);
    // 0x10033ad0
    unsigned char* GetBuffer();
    // 0x10033ae0: forgets the buffer (after m_DirectPlay took it, or after it was freed).
    void ResetBuffer();
    // 0x10033af0: frees the block and forgets it.
    void FreeBuffer();
    // 0x10033c10: appends the low 16 bits of Length bytes; E_FAIL for none or when they do not
    // fit. *WritePosition (when given) is where they went, null on E_FAIL.
    HRESULT AppendBytes(unsigned char** writePosition, const void* data, unsigned long length);
    // 0x10033ca0: the capacity, 0x578 without a buffer.
    unsigned short GetCapacity();
    // 0x10033cc0: bytes written, 0 without a buffer.
    unsigned short GetUsed();
    // 0x10033ce0: capacity minus used.
    unsigned long GetFree();

    unsigned long m_Owner;               // +0x04 first word of every buffer's header (0 for the client)
    CGunAllocator* m_Allocator;          // +0x08
    unsigned char* m_Data;               // +0x0c the data, 0xc bytes into the block; null without one
    unsigned char* m_WritePosition;      // +0x10
    unsigned short m_Capacity;           // +0x14
    unsigned short Pad_0x16;
};

static_assert(sizeof(CGunEndpointBuffer) == 0x18, "CGunEndpointBuffer footprint");

// The endpoint (0x38 bytes, vtable 0x1004b180 at +0x00, the send interface at +0x18).
class CGunClientEndpoint : public CGunEndpointBuffer, public CGunEndpoint
{
public:
    // 0x10033d00: priority 1 (normal), guaranteed off, no auto flush, completion flag 0; the word
    // at +0x2c is not set.
    CGunClientEndpoint(CGunDP8Sender* sender, unsigned long owner, CGunAllocator* allocator);
    // 0x10033e00 / 0x10033e20: the buffer part's destructor.
    ~CGunClientEndpoint() override;

    // 0x10033fd0: one m_DirectPlay send of the buffer through Sender, then the buffer is forgotten.
    // Flags: DPNSEND_NOCOPY with priority 2 high (0x80), 0 low (0x40); DPNSEND_GUARANTEED unless
    // m_NoGuarantee. DPNSUCCESS_PENDING counts as S_OK.
    HRESULT SendBuffer();
    // 0x10034060: grows the buffer for Length more bytes: to used + Length when that is more than
    // half again the capacity, else to half again the capacity.
    HRESULT GrowFor(unsigned long length, unsigned char** data);

    HRESULT __stdcall Slot_0x00(void* out, unsigned long arg2, unsigned long arg3, const void* pieces,
                                int pieceCount) override;
    HRESULT __stdcall Append(void* out, const void* bytes, unsigned long length) override;
    unsigned long __stdcall Slot_0x08() override;
    unsigned long __stdcall GetCapacity() override;
    unsigned long __stdcall GetUsed() override;
    unsigned long __stdcall GetFree() override;
    void __stdcall SetField_0x08(unsigned long value) override;
    unsigned long __stdcall GetField_0x08() override;
    void __stdcall SetField_0x0c(unsigned long value) override;
    unsigned long __stdcall GetField_0x0c() override;
    void __stdcall SetField_0x10(unsigned long value) override;
    unsigned long __stdcall GetField_0x10() override;
    void __stdcall SetField_0x14(unsigned long value) override;
    unsigned long __stdcall GetField_0x14() override;
    HRESULT __stdcall Flush() override;
    HRESULT __stdcall Discard() override;
    void __stdcall SetAutoFlush(unsigned long value) override;
    unsigned long __stdcall GetAutoFlush() override;
    void __stdcall SetCompletionFlag(unsigned char value) override;
    unsigned char __stdcall GetCompletionFlag() override;

    CGunDP8Sender* m_Sender;             // +0x1c the client's send interface
    unsigned long m_Priority;            // +0x20 interface +0x08
    unsigned long m_NoGuarantee;         // +0x24 interface +0x0c
    unsigned long m_Timeout;             // +0x28 interface +0x10, m_DirectPlay's send time-out
    unsigned long m_HeaderWord;          // +0x2c interface +0x14, stored in the header at the send
    unsigned long m_AutoFlush;           // +0x30 interface +0x18
    unsigned char m_CompletionFlag;      // +0x34 interface +0x1c
    unsigned char Pad_0x35[3];
};

static_assert(offsetof(CGunClientEndpoint, m_Sender) == 0x1c && offsetof(CGunClientEndpoint, m_CompletionFlag) == 0x34,
              "endpoint fields");
static_assert(sizeof(CGunClientEndpoint) == 0x38, "CGunClientEndpoint footprint");
