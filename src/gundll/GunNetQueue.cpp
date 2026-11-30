// The event queue: creation, the item copies, Post and Pop under the spin lock, and the
// remaining COM-style slots.
//
// Retail: gundll.dll, CEventQueue (0x1002ef30..0x1002f64f).

#include "GunNetQueue.h"

#include "GunMemory.h"
#include "GunNetAllocator.h"

#include <cstring>
#include <new>

namespace
{
    // .data 0x1005151c: {A12E0C77-D9BB-46C1-9A94-6D78811632FF}, the queue's interface id.
    const GUID GunQueueIid = {0xa12e0c77, 0xd9bb, 0x46c1, {0x9a, 0x94, 0x6d, 0x78, 0x81, 0x16, 0x32, 0xff}};

    // The spin lock Post and Pop take inline (0x1002f24e..0x1002f285, 0x1002f39e..0x1002f3cf): one
    // exchange, then 50 empty loop turns before the next, then Sleep(0) before every further one.
    // Its release on an exception is 0x1002f360.
    void AcquireSpinLock(volatile long* Lock)
    {
        int Spins = 0x32;
        while (InterlockedExchange(Lock, 1) == 1)
        {
            if (Spins > 0)
            {
                for (volatile int Turn = Spins; Turn != 0; --Turn)
                {
                }
                Spins = 0;
            }
            else
            {
                Sleep(static_cast<DWORD>(-Spins));
            }
        }
    }

    void ReleaseSpinLock(volatile long* Lock)
    {
        InterlockedExchange(Lock, 0);
    }
}

// 0x1002ef30. When Init fails the queue is released through its vtable.
HRESULT __stdcall CGunQueue::Create(CGunQueue** Queue, CGunAllocator* Allocator)
{
    CGunQueue* const NewQueue = new (std::nothrow) CGunQueue;
    if (NewQueue == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT Result = NewQueue->Init(Allocator);
    if (Result < 0)
        NewQueue->Release();
    else
        *Queue = NewQueue;
    return Result;
}

// 0x1002efd0
CGunQueue::CGunQueue()
{
    SpinLock = 0;
    TGunQueueLinkPool::Acquire(0xfe);
    Allocator = nullptr;
    Head.Item = nullptr;
    Field_0x2c = 0;
    Count = 0;
    Head.Next = &Head;
    Head.Prev = &Head;
    Field_0x24 = &Head;
    Field_0x28 = &Head;
    bSignal = false;
    Event = nullptr;
    Items = 0;
    Bytes = 0;
    RefCount = 1;
}

// 0x1002f020. The first loop frees the queued items and stops at a link without an item (Post
// never queues one); the allocator is released before the remaining links are returned to the
// pool. The spin lock is not taken.
CGunQueue::~CGunQueue()
{
    if (Event != nullptr)
    {
        CloseHandle(Event);
        Event = nullptr;
    }
    while (Head.Next != &Head)
    {
        FLink* const Link = Head.Next;
        Head.Next = Link->Next;
        Link->Next->Prev = &Head;
        Gun2::GUNQueueMessage* const Item = Link->Item;
        Link->Prev = nullptr;
        Link->Next = nullptr;
        TGunQueueLinkPool::Pool->Free(Link);
        --Count;
        if (Item == nullptr)
            break;
        FreeItem(Item);
    }
    if (Allocator != nullptr)
        Allocator->Release();
    for (FLink* Link = Head.Next; Link != &Head;)
    {
        FLink* const Next = Link->Next;
        TGunQueueLinkPool::Pool->Free(Link);
        Link = Next;
    }
    TGunQueueLinkPool::Release();
}

// 0x1002f0e0. A failed CreateEventA returns HRESULT_FROM_WIN32 of a positive last error, else the
// last error itself (0 counts as success, with no event and no allocator stored).
HRESULT CGunQueue::Init(CGunAllocator* NewAllocator)
{
    if (NewAllocator == nullptr)
        return E_INVALIDARG;
    const HANDLE NewEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    if (NewEvent == nullptr)
    {
        const DWORD Error = GetLastError();
        if (static_cast<long>(Error) > 0)
            return static_cast<HRESULT>((Error & 0xffff) | 0x80070000);
        return static_cast<HRESULT>(Error);
    }
    NewAllocator->AddRef();
    Allocator = NewAllocator;
    Event = NewEvent;
    return S_OK;
}

// 0x1002f1b0. On a match the object is AddRef'ed and stored; otherwise *Object is cleared.
HRESULT __stdcall CGunQueue::QueryInterface(REFIID Iid, void** Object)
{
    if (std::memcmp(&Iid, &GunQueueIid, sizeof(GUID)) != 0 && std::memcmp(&Iid, &IID_IUnknown, sizeof(GUID)) != 0)
    {
        *Object = nullptr;
        return E_NOINTERFACE;
    }
    AddRef();
    *Object = this;
    return S_OK;
}

// 0x1002f150
ULONG __stdcall CGunQueue::AddRef()
{
    return static_cast<ULONG>(InterlockedIncrement(&RefCount));
}

// 0x1002f170: the destructor and operator delete at zero.
ULONG __stdcall CGunQueue::Release()
{
    const long Count = InterlockedDecrement(&RefCount);
    if (Count == 0)
        delete this;
    return static_cast<ULONG>(Count);
}

// 0x1002f210. The copy is made before the lock is taken. When no link can be taken the copy is
// freed with FreeItem, which leaves a flag-4 body alone: the caller's message is then neither
// queued nor freed. The event is set when the list goes from empty to one item in signal mode.
HRESULT __stdcall CGunQueue::Post(const Gun2::GUNQueueMessage* Item)
{
    HRESULT Result = S_OK;
    Gun2::GUNQueueMessage* const Copy = CopyItem(Item);
    AcquireSpinLock(&SpinLock);
    if (Copy == nullptr)
    {
        Result = E_OUTOFMEMORY;
    }
    else
    {
        FLink* const Link = static_cast<FLink*>(TGunQueueLinkPool::Pool->Alloc());
        if (Link == nullptr)
        {
            Result = E_OUTOFMEMORY;
            FreeItem(Copy);
        }
        else
        {
            Link->Item = Copy;
            if ((Copy->Field_0x00 & GunQueueFlag_Front) != 0)
            {
                Link->Prev = &Head;
                Link->Next = Head.Next;
                Head.Next = Link;
                Link->Next->Prev = Link;
            }
            else
            {
                Link->Next = &Head;
                Link->Prev = Head.Prev;
                Head.Prev = Link;
                Link->Prev->Next = Link;
            }
            ++Count;
            if (bSignal && Count == 1)
                SetEvent(Event);
            InterlockedIncrement(&Items);
            InterlockedExchangeAdd(&Bytes, static_cast<long>(Item->Size));
        }
    }
    ReleaseSpinLock(&SpinLock);
    return Result;
}

// 0x1002f370. The lock is released before the handler runs; the counters are updated and the
// copy freed after it returns. The event is reset when the list becomes empty in signal mode.
HRESULT __stdcall CGunQueue::Pop(CGunQueueHandler* Handler)
{
    HRESULT Result = S_OK;
    if (Handler == nullptr)
        return E_INVALIDARG;
    AcquireSpinLock(&SpinLock);
    Gun2::GUNQueueMessage* Item = nullptr;
    if (Head.Next != &Head)
    {
        FLink* const Link = Head.Next;
        Head.Next = Link->Next;
        Link->Next->Prev = &Head;
        Item = Link->Item;
        Link->Prev = nullptr;
        Link->Next = nullptr;
        TGunQueueLinkPool::Pool->Free(Link);
        --Count;
        if (Item != nullptr && bSignal && Count == 0)
            ResetEvent(Event);
    }
    ReleaseSpinLock(&SpinLock);
    if (Item == nullptr)
        return E_PENDING;
    if (Handler->OnQueueItem(Item) < 0)
        Result = S_FALSE;
    InterlockedDecrement(&Items);
    InterlockedExchangeAdd(&Bytes, -static_cast<long>(Item->Size));
    FreeItem(Item);
    return Result;
}

// 0x1002f4a0. Switching the mode off while items wait resets the event; switching it on while
// items wait sets it.
HRESULT __stdcall CGunQueue::SetSignalMode(bool bNewSignal)
{
    if (bSignal)
    {
        if (!bNewSignal && Count != 0)
        {
            ResetEvent(Event);
            bSignal = false;
            return S_OK;
        }
        if (bSignal)
        {
            bSignal = bNewSignal;
            return S_OK;
        }
    }
    if (bNewSignal && Count != 0)
        SetEvent(Event);
    bSignal = bNewSignal;
    return S_OK;
}

// 0x1002f500
HANDLE __stdcall CGunQueue::GetEvent()
{
    return Event;
}

// 0x1002f510
HRESULT __stdcall CGunQueue::GetStats(unsigned long* Stats)
{
    Stats[0] = static_cast<unsigned long>(Items);
    Stats[1] = static_cast<unsigned long>(Bytes);
    return S_OK;
}

// 0x1002f490
HRESULT __stdcall CGunQueue::NotImplemented(void* Argument)
{
    (void)Argument;
    return E_NOTIMPL;
}

// 0x1002f530. Flag 2: the body is AddRef'ed and shared; flag 4: the body pointer is kept; flags
// 0: Size bytes are copied into a block of the allocator, or no body for Size 0. The item itself
// is a 0x14-byte block of the allocator.
Gun2::GUNQueueMessage* CGunQueue::CopyItem(const Gun2::GUNQueueMessage* Item)
{
    Gun2::GUNQueueMessage* const Copy = static_cast<Gun2::GUNQueueMessage*>(Allocator->Alloc(sizeof(Gun2::GUNQueueMessage)));
    if (Copy == nullptr)
        return nullptr;
    Gun2::GUNMessage* Body;
    if ((Item->Field_0x00 & GunQueueFlag_ComBody) != 0)
    {
        IUnknown* const Object = reinterpret_cast<IUnknown*>(Item->Body);
        Object->AddRef();
        Body = Item->Body;
    }
    else if ((Item->Field_0x00 & GunQueueFlag_KeepBody) != 0)
    {
        Body = Item->Body;
    }
    else if (Item->Size == 0)
    {
        Body = nullptr;
    }
    else
    {
        Body = static_cast<Gun2::GUNMessage*>(Allocator->Alloc(Item->Size));
        if (Body == nullptr)
        {
            Allocator->Free(Copy);
            return nullptr;
        }
        std::memcpy(Body, Item->Body, Item->Size);
    }
    Copy->Kind = Item->Kind;
    Copy->Field_0x00 = Item->Field_0x00;
    Copy->Field_0x08 = Item->Field_0x08;
    Copy->Body = Body;
    Copy->Size = Item->Size;
    return Copy;
}

// 0x1002f5d0
void CGunQueue::FreeItem(Gun2::GUNQueueMessage* Item)
{
    if (Item->Body != nullptr)
    {
        if ((Item->Field_0x00 & GunQueueFlag_ComBody) != 0)
        {
            reinterpret_cast<IUnknown*>(Item->Body)->Release();
            Allocator->Free(Item);
            return;
        }
        if ((Item->Field_0x00 & GunQueueFlag_KeepBody) == 0 && Item->Size != 0)
            Allocator->Free(Item->Body);
    }
    Allocator->Free(Item);
}
