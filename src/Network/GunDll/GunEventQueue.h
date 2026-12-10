// The event queue of gundll.dll: a COM-style object that takes items from any thread and hands
// them, one at a time, to a handler on the thread that pops them. The connection keeps one for
// the events of its reader; the DirectPlay transport keeps one between DirectPlay's threads and
// the dispatching thread.
//
// Items are Gun2::GUNQueueMessage (GunDll.h): {flags, kind, word, size, body}. Post copies the
// item (CopyItem), so it may live on the caller's stack: with GUN_QUEUE_FLAG_KEEP_BODY the body
// pointer is kept as it is (a message, owned by the queue from then on), with flags 0 the Size
// bytes at Body are copied (a transport event) or, for Size 0, there is no body (the HostData
// flush). GUN_QUEUE_FLAG_COM_BODY makes the body a COM object the queue AddRefs and Releases;
// GUN_QUEUE_FLAG_FRONT puts the item at the front. A spin lock (InterlockedExchange, 50 spins,
// then Sleep(0)) guards the list; the item and byte counts are interlocked.
//
// Retail: gundll.dll, class CEventQueue.

#pragma once

#include "GunDll/GunDll.h"

#include <windows.h>

#include <cstddef>

class CGunAllocator;

// Flags of a queue item, tested by Post, CopyItem and FreeItem.
constexpr unsigned long GUN_QUEUE_FLAG_FRONT = 1;     // queued at the front
constexpr unsigned long GUN_QUEUE_FLAG_COM_BODY = 2;   // the body is AddRef'ed, then Released
constexpr unsigned long GUN_QUEUE_FLAG_KEEP_BODY = 4;  // the body pointer is kept, never freed

// Kinds of the items of a connection's event queue (Gun2::GUNQueueMessage::kind). The items of the
// transport queue have the kinds GUN_TRANSPORT_RECEIVE and GUN_TRANSPORT_MESSAGE (GunDP8Client.h).
enum GunQueueItemKind : unsigned long
{
    GUN_QUEUE_ITEM_TRANSPORT_EVENT = 0, // a GunTransportEvent, copied by the queue
    GUN_QUEUE_ITEM_MESSAGE = 1,         // a message, owned by the queue
    GUN_QUEUE_ITEM_HOST_DATA_FLUSH = 2, // no body
};

// The queue item {Flags, Kind, MessageID, Size, Body}, built inline by every poster of the original.
inline Gun2::GUNQueueMessage GunQueueItem(unsigned long flags, unsigned long kind, unsigned long messageID,
                                          unsigned long size, void* body)
{
    Gun2::GUNQueueMessage item;
    item.Flags = flags;
    item.Kind = kind;
    item.MessageID = messageID;
    item.Size = size;
    item.Body = static_cast<Gun2::GUNMessage*>(body);
    return item;
}

// The handler a queue's Pop calls with each item. The connection's internal sink and the
// transport glue implement it.
class CGunQueueHandler
{
public:
    virtual HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage* item) = 0;
};

// The queue's interface.
class CGunEventQueue
{
public:
    virtual HRESULT __stdcall QueryInterface(REFIID iid, void** object) = 0;
    virtual ULONG __stdcall AddRef() = 0;
    virtual ULONG __stdcall Release() = 0;
    // Queues a copy of item. E_OUTOFMEMORY when no link can be taken.
    virtual HRESULT __stdcall Post(const Gun2::GUNQueueMessage* item) = 0;
    // Takes the first item and calls handler with it. E_PENDING when the queue is empty, else
    // S_FALSE when the handler failed and S_OK when it did not.
    virtual HRESULT __stdcall Pop(CGunQueueHandler* handler) = 0;
    // Whether the event is set while items wait.
    virtual HRESULT __stdcall SetSignalMode(bool signal) = 0;
    // The manual-reset event.
    virtual HANDLE __stdcall GetEvent() = 0;
    // {items, bytes} waiting.
    virtual HRESULT __stdcall GetStats(unsigned long* stats) = 0;
};

// The queue.
class CGunQueue : public CGunEventQueue
{
public:
    // A link of the list: {next, prev, item}, from the shared pool GunQueueLinkPool.
    struct FLink
    {
        FLink* Next;
        FLink* Prev;
        Gun2::GUNQueueMessage* Item;
    };

    // A new queue that allocates its item copies with allocator. E_OUTOFMEMORY, or the
    // result of Init (the queue is released then).
    static HRESULT __stdcall Create(CGunQueue** queue, CGunAllocator* allocator);

    // Takes the link pool (GunQueueLinkPool::Acquire(0xfe)); reference count 1.
    CGunQueue();
    // Closes the event and frees every item still queued.
    ~CGunQueue();
    // The event (manual reset, not signalled) and a reference to allocator.
    HRESULT Init(CGunAllocator* allocator);

    HRESULT __stdcall QueryInterface(REFIID iid, void** object) override;
    ULONG __stdcall AddRef() override;
    ULONG __stdcall Release() override;
    HRESULT __stdcall Post(const Gun2::GUNQueueMessage* item) override;
    HRESULT __stdcall Pop(CGunQueueHandler* handler) override;
    HRESULT __stdcall SetSignalMode(bool signal) override;
    HANDLE __stdcall GetEvent() override;
    HRESULT __stdcall GetStats(unsigned long* stats) override;
    // E_NOTIMPL.
    virtual HRESULT __stdcall NotImplemented(void* argument);

    // A copy of item from the allocator; null when memory runs out.
    Gun2::GUNQueueMessage* CopyItem(const Gun2::GUNQueueMessage* item);
    // Frees a copy and, by its flags, its body.
    void FreeItem(Gun2::GUNQueueMessage* item);

private:
    volatile long m_SpinLock;            // 1 while a thread holds the list
    CGunAllocator* m_Allocator;
    volatile long m_RefCount;
    bool m_Signal;                      // set the event while items wait (0 from the ctor)
    HANDLE m_Event;                      // manual reset
    FLink m_Head;                        // the list's sentinel; m_Head.Item is unused (0)
    FLink* Field_0x24;                 // points at m_Head; not read
    FLink* Field_0x28;                 // points at m_Head; not read
    unsigned long Field_0x2c;          // 0; not read
    unsigned long m_Count;               // items in the list (under the lock)
    volatile long m_Bytes;               // sum of the items' Size (interlocked)
    volatile long m_Items;               // items posted and not yet handled (interlocked)
};
