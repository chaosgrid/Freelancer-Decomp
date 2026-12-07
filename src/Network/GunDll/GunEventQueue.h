// The event queue of gundll.dll: a COM-style object that takes items from any thread and hands
// them, one at a time, to a handler on the thread that pops them. The connection keeps one for
// the events of its reader; the DirectPlay transport keeps one between DirectPlay's threads and
// the dispatching thread.
//
// Items are Gun2::GUNQueueMessage (GunDll.h): {flags, kind, word, size, body}. Post copies the
// item (0x1002f530), so it may live on the caller's stack: with flag 4 the body pointer is kept
// as it is (a message, owned by the queue from then on), with flags 0 the Size bytes at Body are
// copied (a transport event) or, for Size 0, there is no body (the HostData flush). Flag 2 makes the body a COM object the queue AddRefs and Releases; flag 1 puts
// the item at the front. A spin lock (InterlockedExchange, 50 spins, then Sleep(0)) guards the
// list; the item and byte counts are interlocked.
//
// Retail: gundll.dll, CEventQueue (0x1002ef30..0x1002f64f; vtables 0x1004ad94, 0x1004ad70).

#pragma once

#include "GunDll/GunDll.h"

#include <windows.h>

#include <cstddef>

class CGunAllocator;

// Flags of a queue item (+0x00), tested by 0x1002f210 / 0x1002f530 / 0x1002f5d0.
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

// The handler a queue's Pop calls with each item: slot +0x00, __stdcall, RET 8. The connection's
// internal sink (vtable 0x100492b0) and the transport glue (vtable 0x10049540) implement it.
class CGunQueueHandler
{
public:
    virtual HRESULT __stdcall OnQueueItem(Gun2::GUNQueueMessage* item) = 0;
};

// The base class (vtable 0x1004ad94: eight _purecall slots).
class CGunEventQueue
{
public:
    // Slot +0x00, 0x1002f1b0.
    virtual HRESULT __stdcall QueryInterface(REFIID iid, void** object) = 0;
    // Slot +0x04, 0x1002f150.
    virtual ULONG __stdcall AddRef() = 0;
    // Slot +0x08, 0x1002f170.
    virtual ULONG __stdcall Release() = 0;
    // Slot +0x0c, 0x1002f210: queues a copy of Item. E_OUTOFMEMORY when no link can be taken.
    virtual HRESULT __stdcall Post(const Gun2::GUNQueueMessage* item) = 0;
    // Slot +0x10, 0x1002f370: takes the first item and calls Handler with it. E_PENDING when the
    // queue is empty, else S_FALSE when the handler failed and S_OK when it did not.
    virtual HRESULT __stdcall Pop(CGunQueueHandler* handler) = 0;
    // Slot +0x14, 0x1002f4a0: whether the event is set while items wait.
    virtual HRESULT __stdcall SetSignalMode(bool signal) = 0;
    // Slot +0x18, 0x1002f500: the manual-reset event.
    virtual HANDLE __stdcall GetEvent() = 0;
    // Slot +0x1c, 0x1002f510: {items, bytes} waiting.
    virtual HRESULT __stdcall GetStats(unsigned long* stats) = 0;
};

// The queue (0x3c bytes, vtable 0x1004ad70).
class CGunQueue : public CGunEventQueue
{
public:
    // A link of the list: {next, prev, item}, 12 bytes from the shared pool 0x1005504c.
    // Retail size 0xc.
    struct FLink
    {
        FLink* Next;
        FLink* Prev;
        Gun2::GUNQueueMessage* Item;
    };

    // 0x1002ef30: a new queue that allocates its item copies with Allocator. E_OUTOFMEMORY, or the
    // result of Init (the queue is released then).
    static HRESULT __stdcall Create(CGunQueue** queue, CGunAllocator* allocator);

    // 0x1002efd0: takes the link pool (GunQueueLinkPool::Acquire(0xfe)); reference count 1.
    CGunQueue();
    // 0x1002f020: closes the event and frees every item still queued.
    ~CGunQueue();
    // 0x1002f0e0: the event (manual reset, not signalled) and a reference to Allocator.
    HRESULT Init(CGunAllocator* allocator);

    HRESULT __stdcall QueryInterface(REFIID iid, void** object) override;
    ULONG __stdcall AddRef() override;
    ULONG __stdcall Release() override;
    HRESULT __stdcall Post(const Gun2::GUNQueueMessage* item) override;
    HRESULT __stdcall Pop(CGunQueueHandler* handler) override;
    HRESULT __stdcall SetSignalMode(bool signal) override;
    HANDLE __stdcall GetEvent() override;
    HRESULT __stdcall GetStats(unsigned long* stats) override;
    // Slot +0x20, 0x1002f490: E_NOTIMPL.
    virtual HRESULT __stdcall NotImplemented(void* argument);

    // 0x1002f530: a copy of Item from the allocator; null when memory runs out.
    Gun2::GUNQueueMessage* CopyItem(const Gun2::GUNQueueMessage* item);
    // 0x1002f5d0: frees a copy and, by its flags, its body.
    void FreeItem(Gun2::GUNQueueMessage* item);

private:
    volatile long m_SpinLock;            // +0x04 1 while a thread holds the list
    CGunAllocator* m_Allocator;          // +0x08
    volatile long m_RefCount;            // +0x0c
    bool m_Signal;                      // +0x10 set the event while items wait (0 from the ctor)
    HANDLE m_Event;                      // +0x14 manual reset
    FLink m_Head;                        // +0x18 the list's sentinel; Head.Item is unused (0)
    FLink* Field_0x24;                 // +0x24 points at Head (0x1002effb); not read
    FLink* Field_0x28;                 // +0x28 points at Head (0x1002effe); not read
    unsigned long Field_0x2c;          // +0x2c 0; not read
    unsigned long m_Count;               // +0x30 items in the list (under the lock)
    volatile long m_Bytes;               // +0x34 sum of the items' Size (interlocked)
    volatile long m_Items;               // +0x38 items posted and not yet handled (interlocked)
};
