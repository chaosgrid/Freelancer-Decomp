// The Async work-item service: AddWork runs an Action on the calling thread at once, so the
// "asynchronous" queue never holds anything.
//
// Startup and Shutdown only count references. Without bDeleteWhenDone the Action keeps an event
// that AddWork signals after the run, for a caller that waits on it. DumpWorkQueue and
// WorkQueueSize are empty stubs. The declarations are in common_async.h.
//
// Retail: Common.dll (062fd400..062fd5e0).

#include "common_async.h"

#include <cstdlib>
#include <windows.h>

namespace
{
    int g_async_refcount = 0;
}

namespace Async
{
    void __cdecl Startup()
    {
        // 0x9d5d0
        ++g_async_refcount;
    }

    void __cdecl Shutdown()
    {
        --g_async_refcount;
    }

    Action::Action(bool bInDeleteWhenDone)
    {
        // 0x062fd400
        bDeleteWhenDone = bInDeleteWhenDone;
        hEvent = nullptr;
    }

    Action::Action(Action const& Other)
    {
        // 0x062fd420: copies both fields, the event handle included.
        bDeleteWhenDone = Other.bDeleteWhenDone;
        hEvent = Other.hEvent;
    }

    Action::~Action()
    {
        // 0x062fd540
        if (hEvent != nullptr)
            CloseHandle(hEvent);
    }

    void* Action::operator new(size_t Size)
    {
        // 0x062fd560: msvcrt malloc
        return malloc(Size);
    }

    void Action::operator delete(void* Ptr)
    {
        // 0x062fd570: msvcrt free
        free(Ptr);
    }

    bool __cdecl AddWork(Action* Work)
    {
        // 0x062fd580
        if (!Work->bDeleteWhenDone)
            Work->hEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);

        Work->Run();

        if (Work->bDeleteWhenDone)
        {
            delete Work;
            return true;
        }

        SetEvent(Work->hEvent);
        return true;
    }

    void __cdecl DumpWorkQueue()
    {
        // 0x062a8920 (empty)
    }

    int __cdecl WorkQueueSize()
    {
        // 0x06325390
        return 0;
    }
}
