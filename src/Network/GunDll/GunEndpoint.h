// A transport endpoint: the send buffer of one remote player (for the client: the server) and its
// send interface (append, sizes, send options, flush).
//
// The sink appends a message's bytes and flushes them at once, which gives one DirectPlay send
// per message. The buffer is one allocator block of a 0xc-byte header {owner word, a word the
// send stores, the send-complete flag} and at least 0x578 data bytes; its sizes are 16-bit, so a
// buffer holds at most 0xfff3 bytes. The flush hands the block to DirectPlay (DPNSEND_NOCOPY),
// which keeps it until DPN_MSGID_SEND_COMPLETE frees it.
//
// Retail: gundll.dll, class CEndpoint.

#pragma once

#include <windows.h>

#include <cstddef>

class CGunAllocator;
class CGunDP8Sender;

class CGunEndpoint
{
public:
    // Appends a record; not reached from the client's paths.
    virtual HRESULT __stdcall Slot_0x00(void* out, unsigned long arg2, unsigned long arg3, const void* pieces,
                                        int pieceCount) = 0;
    // Appends length bytes of data to the send buffer, growing it or flushing first when they
    // do not fit. out is passed on to the buffer's append (AppendBytes).
    virtual HRESULT __stdcall Append(void* out, const void* data, unsigned long length) = 0;
    // m_Owner.
    virtual unsigned long __stdcall Slot_0x08() = 0;
    virtual unsigned long __stdcall GetCapacity() = 0;
    // Bytes waiting in the send buffer.
    virtual unsigned long __stdcall GetUsed() = 0;
    virtual unsigned long __stdcall GetFree() = 0;
    // Setters and getters of four send options, read by the flush: the priority chooses the
    // send priority, a nonzero no-guarantee drops DPNSEND_GUARANTEED, the time-out and the
    // header word are passed to the send.
    virtual void __stdcall SetPriority(unsigned long value) = 0;
    virtual unsigned long __stdcall GetPriority() = 0;
    virtual void __stdcall SetNoGuarantee(unsigned long value) = 0;
    virtual unsigned long __stdcall GetNoGuarantee() = 0;
    virtual void __stdcall SetTimeout(unsigned long value) = 0;
    virtual unsigned long __stdcall GetTimeout() = 0;
    virtual void __stdcall SetHeaderWord(unsigned long value) = 0;
    virtual unsigned long __stdcall GetHeaderWord() = 0;
    // Sends what the buffer holds; S_OK when it is empty.
    virtual HRESULT __stdcall Flush() = 0;
    // Frees the buffer unsent. S_OK.
    virtual HRESULT __stdcall Discard() = 0;
    // Nonzero makes Append flush a full buffer instead of growing it.
    virtual void __stdcall SetAutoFlush(unsigned long value) = 0;
    virtual unsigned long __stdcall GetAutoFlush() = 0;
    // A byte the flush copies into the buffer's header; nonzero makes the DirectPlay handler
    // queue the send's completion instead of freeing the buffer at once.
    virtual void __stdcall SetCompletionFlag(unsigned char value) = 0;
    virtual unsigned char __stdcall GetCompletionFlag() = 0;
};

// The buffer part of an endpoint.
class CGunEndpointBuffer
{
public:
    // AddRefs allocator.
    CGunEndpointBuffer(unsigned long owner, CGunAllocator* allocator);
    // Releases the allocator; a buffer still held is not freed.
    virtual ~CGunEndpointBuffer();

    // A new buffer of max(size, 0x578) bytes (16-bit) behind the 0xc-byte header,
    // whose first word is m_Owner. E_INVALIDARG when header and data reach 0x10000 bytes,
    // E_OUTOFMEMORY when the block cannot be allocated. *data (when given) is the data start.
    HRESULT AllocBuffer(unsigned long size, unsigned char** data);
    // The buffer moved to a block of size (16-bit) data bytes, its content kept.
    HRESULT GrowBuffer(unsigned long size, unsigned char** data);
    unsigned char* GetBuffer();
    // Forgets the buffer (after DirectPlay took it, or after it was freed).
    void ResetBuffer();
    // Frees the block and forgets it.
    void FreeBuffer();
    // Appends the low 16 bits of length bytes; E_FAIL for none or when they do not
    // fit. *writePosition (when given) is where they went, null on E_FAIL.
    HRESULT AppendBytes(unsigned char** writePosition, const void* data, unsigned long length);
    // The capacity, 0x578 without a buffer.
    unsigned short GetCapacity();
    // Bytes written, 0 without a buffer.
    unsigned short GetUsed();
    // Capacity minus used.
    unsigned long GetFree();

protected:
    unsigned long m_Owner;               // first word of every buffer's header (0 for the client)

private:
    CGunAllocator* m_Allocator;
    unsigned char* m_Data;               // the data, 0xc bytes into the block; null without one
    unsigned char* m_WritePosition;
    unsigned short m_Capacity;
};

// The client's endpoint: the send buffer and the send interface.
class CGunClientEndpoint : public CGunEndpointBuffer, public CGunEndpoint
{
public:
    // GUN_PRIORITY_NORMAL, guaranteed off, no auto flush, completion flag 0; m_HeaderWord is not
    // set.
    CGunClientEndpoint(CGunDP8Sender* sender, unsigned long owner, CGunAllocator* allocator);
    // The buffer part's destructor.
    ~CGunClientEndpoint() override;

    // One DirectPlay send of the buffer through m_Sender, then the buffer is forgotten.
    // Flags: DPNSEND_NOCOPY, with DPNSEND_PRIORITY_HIGH or DPNSEND_PRIORITY_LOW for those
    // priorities; DPNSEND_GUARANTEED unless m_NoGuarantee. DPNSUCCESS_PENDING counts as S_OK.
    HRESULT SendBuffer();
    // Grows the buffer for length more bytes: to used + length when that is more than
    // half again the capacity, else to half again the capacity.
    HRESULT GrowFor(unsigned long length, unsigned char** data);

    HRESULT __stdcall Slot_0x00(void* out, unsigned long arg2, unsigned long arg3, const void* pieces,
                                int pieceCount) override;
    HRESULT __stdcall Append(void* out, const void* bytes, unsigned long length) override;
    unsigned long __stdcall Slot_0x08() override;
    unsigned long __stdcall GetCapacity() override;
    unsigned long __stdcall GetUsed() override;
    unsigned long __stdcall GetFree() override;
    void __stdcall SetPriority(unsigned long value) override;
    unsigned long __stdcall GetPriority() override;
    void __stdcall SetNoGuarantee(unsigned long value) override;
    unsigned long __stdcall GetNoGuarantee() override;
    void __stdcall SetTimeout(unsigned long value) override;
    unsigned long __stdcall GetTimeout() override;
    void __stdcall SetHeaderWord(unsigned long value) override;
    unsigned long __stdcall GetHeaderWord() override;
    HRESULT __stdcall Flush() override;
    HRESULT __stdcall Discard() override;
    void __stdcall SetAutoFlush(unsigned long value) override;
    unsigned long __stdcall GetAutoFlush() override;
    void __stdcall SetCompletionFlag(unsigned char value) override;
    unsigned char __stdcall GetCompletionFlag() override;

private:
    CGunDP8Sender* m_Sender;             // the client's send interface
    unsigned long m_Priority;
    unsigned long m_NoGuarantee;
    unsigned long m_Timeout;             // DirectPlay's send time-out
    unsigned long m_HeaderWord;          // stored in the header at the send
    unsigned long m_AutoFlush;
    unsigned char m_CompletionFlag;
};
