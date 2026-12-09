// The event queue: creation, the item copies, Post and Pop under the spin lock, and the
// remaining COM-style slots.
//
// Retail: gundll.dll, CEventQueue (0x1002ef30..0x1002f64f).

#include "GunEventQueue.h"

#include "GunMemory.h"
#include "GunAllocator.h"

#include <cstring>
#include <new>

// Helpers local to this file.
namespace
{
    // .data 0x1005151c: {A12E0C77-D9BB-46C1-9A94-6D78811632FF}, the queue's interface id.
    const GUID GUN_QUEUE_IID = {0xa12e0c77, 0xd9bb, 0x46c1, {0x9a, 0x94, 0x6d, 0x78, 0x81, 0x16, 0x32, 0xff}};

    // The spin lock Post and Pop take inline (0x1002f24e..0x1002f285, 0x1002f39e..0x1002f3cf): one
    // exchange, then 50 empty loop turns before the next, then Sleep(0) before every further one.
    // Its release on an exception is 0x1002f360.
    void AcquireSpinLock(volatile long* lock)
    {
        int spins = 0x32;
        while (InterlockedExchange(lock, 1) == 1)
        {
            if (spins > 0)
            {
                for (volatile int turn = spins; turn != 0; --turn)
                {
                }
                spins = 0;
            }
            else
            {
                Sleep((DWORD)(-spins));
            }
        }
    }

    void ReleaseSpinLock(volatile long* lock)
    {
        InterlockedExchange(lock, 0);
    }
} // namespace

// When Init fails the queue is released through its vtable.
// Retail: 0x1002ef30
HRESULT __stdcall CGunQueue::Create(CGunQueue** queue, CGunAllocator* allocator)
{
    CGunQueue* const newQueue = new (std::nothrow) CGunQueue;
    if (newQueue == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT result = newQueue->Init(allocator);
    if (result < 0)
        newQueue->Release();
    else
        *queue = newQueue;
    return result;
}

// Retail: 0x1002efd0
CGunQueue::CGunQueue()
{
    m_SpinLock = 0;
    GunQueueLinkPool::Acquire(0xfe);
    m_Allocator = nullptr;
    m_Head.Item = nullptr;
    Field_0x2c = 0;
    m_Count = 0;
    m_Head.Next = &m_Head;
    m_Head.Prev = &m_Head;
    Field_0x24 = &m_Head;
    Field_0x28 = &m_Head;
    m_Signal = false;
    m_Event = nullptr;
    m_Items = 0;
    m_Bytes = 0;
    m_RefCount = 1;
}

// The first loop frees the queued items and stops at a link without an item (Post
// never queues one); the allocator is released before the remaining links are returned to the
// pool. The spin lock is not taken.
// Retail: 0x1002f020
CGunQueue::~CGunQueue()
{
    if (m_Event != nullptr)
    {
        CloseHandle(m_Event);
        m_Event = nullptr;
    }
    while (m_Head.Next != &m_Head)
    {
        FLink* const link = m_Head.Next;
        m_Head.Next = link->Next;
        link->Next->Prev = &m_Head;
        Gun2::GUNQueueMessage* const item = link->Item;
        link->Prev = nullptr;
        link->Next = nullptr;
        GunQueueLinkPool::s_Pool->Free(link);
        --m_Count;
        if (item == nullptr)
            break;
        FreeItem(item);
    }
    if (m_Allocator != nullptr)
        m_Allocator->Release();
    for (FLink* link = m_Head.Next; link != &m_Head;)
    {
        FLink* const next = link->Next;
        GunQueueLinkPool::s_Pool->Free(link);
        link = next;
    }
    GunQueueLinkPool::Release();
}

// A failed CreateEventA returns HRESULT_FROM_WIN32 of a positive last error, else the
// last error itself (0 counts as success, with no event and no allocator stored).
// Retail: 0x1002f0e0
HRESULT CGunQueue::Init(CGunAllocator* newAllocator)
{
    if (newAllocator == nullptr)
        return E_INVALIDARG;
    const HANDLE newEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    if (newEvent == nullptr)
    {
        const DWORD error = GetLastError();
        if ((long)error > 0)
            return (HRESULT)((error & 0xffff) | 0x80070000);
        return (HRESULT)error;
    }
    newAllocator->AddRef();
    m_Allocator = newAllocator;
    m_Event = newEvent;
    return S_OK;
}

// On a match the object is AddRef'ed and stored; otherwise *Object is cleared.
// Retail: 0x1002f1b0
HRESULT __stdcall CGunQueue::QueryInterface(REFIID iid, void** object)
{
    if (std::memcmp(&iid, &GUN_QUEUE_IID, sizeof(GUID)) != 0 && std::memcmp(&iid, &IID_IUnknown, sizeof(GUID)) != 0)
    {
        *object = nullptr;
        return E_NOINTERFACE;
    }
    AddRef();
    *object = this;
    return S_OK;
}

// Retail: 0x1002f150
ULONG __stdcall CGunQueue::AddRef()
{
    return (ULONG)InterlockedIncrement(&m_RefCount);
}

// The destructor and operator delete at zero.
// Retail: 0x1002f170
ULONG __stdcall CGunQueue::Release()
{
    const long count = InterlockedDecrement(&m_RefCount);
    if (count == 0)
        delete this;
    return (ULONG)count;
}

// The copy is made before the lock is taken. When no link can be taken the copy is
// freed with FreeItem, which leaves a flag-4 body alone: the caller's message is then neither
// queued nor freed. The event is set when the list goes from empty to one item in signal mode.
// Retail: 0x1002f210
HRESULT __stdcall CGunQueue::Post(const Gun2::GUNQueueMessage* item)
{
    HRESULT result = S_OK;
    Gun2::GUNQueueMessage* const copy = CopyItem(item);
    AcquireSpinLock(&m_SpinLock);
    if (copy == nullptr)
    {
        result = E_OUTOFMEMORY;
    }
    else
    {
        FLink* const link = static_cast<FLink*>(GunQueueLinkPool::s_Pool->Alloc());
        if (link == nullptr)
        {
            result = E_OUTOFMEMORY;
            FreeItem(copy);
        }
        else
        {
            link->Item = copy;
            if ((copy->Flags & GUN_QUEUE_FLAG_FRONT) != 0)
            {
                link->Prev = &m_Head;
                link->Next = m_Head.Next;
                m_Head.Next = link;
                link->Next->Prev = link;
            }
            else
            {
                link->Next = &m_Head;
                link->Prev = m_Head.Prev;
                m_Head.Prev = link;
                link->Prev->Next = link;
            }
            ++m_Count;
            if (m_Signal && m_Count == 1)
                SetEvent(m_Event);
            InterlockedIncrement(&m_Items);
            InterlockedExchangeAdd(&m_Bytes, (long)item->Size);
        }
    }
    ReleaseSpinLock(&m_SpinLock);
    return result;
}

// The lock is released before the handler runs; the counters are updated and the
// copy freed after it returns. The event is reset when the list becomes empty in signal mode.
// Retail: 0x1002f370
HRESULT __stdcall CGunQueue::Pop(CGunQueueHandler* handler)
{
    HRESULT result = S_OK;
    if (handler == nullptr)
        return E_INVALIDARG;
    AcquireSpinLock(&m_SpinLock);
    Gun2::GUNQueueMessage* item = nullptr;
    if (m_Head.Next != &m_Head)
    {
        FLink* const link = m_Head.Next;
        m_Head.Next = link->Next;
        link->Next->Prev = &m_Head;
        item = link->Item;
        link->Prev = nullptr;
        link->Next = nullptr;
        GunQueueLinkPool::s_Pool->Free(link);
        --m_Count;
        if (item != nullptr && m_Signal && m_Count == 0)
            ResetEvent(m_Event);
    }
    ReleaseSpinLock(&m_SpinLock);
    if (item == nullptr)
        return E_PENDING;
    if (handler->OnQueueItem(item) < 0)
        result = S_FALSE;
    InterlockedDecrement(&m_Items);
    InterlockedExchangeAdd(&m_Bytes, -(long)item->Size);
    FreeItem(item);
    return result;
}

// Switching the mode off while items wait resets the event; switching it on while
// items wait sets it.
// Retail: 0x1002f4a0
HRESULT __stdcall CGunQueue::SetSignalMode(bool newSignal)
{
    if (m_Signal)
    {
        if (!newSignal && m_Count != 0)
        {
            ResetEvent(m_Event);
            m_Signal = false;
            return S_OK;
        }
        if (m_Signal)
        {
            m_Signal = newSignal;
            return S_OK;
        }
    }
    if (newSignal && m_Count != 0)
        SetEvent(m_Event);
    m_Signal = newSignal;
    return S_OK;
}

// Retail: 0x1002f500
HANDLE __stdcall CGunQueue::GetEvent()
{
    return m_Event;
}

// Retail: 0x1002f510
HRESULT __stdcall CGunQueue::GetStats(unsigned long* stats)
{
    stats[0] = (unsigned long)m_Items;
    stats[1] = (unsigned long)m_Bytes;
    return S_OK;
}

// Retail: 0x1002f490
HRESULT __stdcall CGunQueue::NotImplemented(void* argument)
{
    (void)argument;
    return E_NOTIMPL;
}

// Flag 2: the body is AddRef'ed and shared; flag 4: the body pointer is kept; flags
// 0: Size bytes are copied into a block of the allocator, or no body for Size 0. The item itself
// is a 0x14-byte block of the allocator.
// Retail: 0x1002f530
Gun2::GUNQueueMessage* CGunQueue::CopyItem(const Gun2::GUNQueueMessage* item)
{
    Gun2::GUNQueueMessage* const copy = static_cast<Gun2::GUNQueueMessage*>(m_Allocator->Alloc(sizeof(Gun2::GUNQueueMessage)));
    if (copy == nullptr)
        return nullptr;
    Gun2::GUNMessage* body;
    if ((item->Flags & GUN_QUEUE_FLAG_COM_BODY) != 0)
    {
        IUnknown* const object = reinterpret_cast<IUnknown*>(item->Body);
        object->AddRef();
        body = item->Body;
    }
    else if ((item->Flags & GUN_QUEUE_FLAG_KEEP_BODY) != 0)
    {
        body = item->Body;
    }
    else if (item->Size == 0)
    {
        body = nullptr;
    }
    else
    {
        body = static_cast<Gun2::GUNMessage*>(m_Allocator->Alloc(item->Size));
        if (body == nullptr)
        {
            m_Allocator->Free(copy);
            return nullptr;
        }
        std::memcpy(body, item->Body, item->Size);
    }
    copy->Kind = item->Kind;
    copy->Flags = item->Flags;
    copy->MessageID = item->MessageID;
    copy->Body = body;
    copy->Size = item->Size;
    return copy;
}

// Retail: 0x1002f5d0
void CGunQueue::FreeItem(Gun2::GUNQueueMessage* item)
{
    if (item->Body != nullptr)
    {
        if ((item->Flags & GUN_QUEUE_FLAG_COM_BODY) != 0)
        {
            reinterpret_cast<IUnknown*>(item->Body)->Release();
            m_Allocator->Free(item);
            return;
        }
        if ((item->Flags & GUN_QUEUE_FLAG_KEEP_BODY) == 0 && item->Size != 0)
            m_Allocator->Free(item->Body);
    }
    m_Allocator->Free(item);
}
