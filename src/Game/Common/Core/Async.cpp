// The Async work-item service: AddWork runs an Action on the calling thread at once, so the
// "asynchronous" queue never holds anything.
//
// Startup and Shutdown only count references. Without m_DeleteWhenDone the Action keeps an event
// that AddWork signals after the run, for a caller that waits on it. DumpWorkQueue and
// WorkQueueSize are empty stubs. The declarations are in Async.h.
//
// Retail: Common.dll (062fd400..062fd5e0).

#include "Common/Async.h"

#include <cstdlib>
#include <windows.h>

// Variables local to this file.
namespace
{
    int g_AsyncRefcount = 0;
} // namespace

namespace Async
{
    void __cdecl Startup()
    {
        // 0x9d5d0
        ++g_AsyncRefcount;
    }

    void __cdecl Shutdown()
    {
        --g_AsyncRefcount;
    }

    CAction::CAction(bool inDeleteWhenDone)
    {
        // 0x062fd400
        m_DeleteWhenDone = inDeleteWhenDone;
        m_Event = nullptr;
    }

    CAction::CAction(CAction const& other)
    {
        // 0x062fd420: copies both fields, the event handle included.
        m_DeleteWhenDone = other.m_DeleteWhenDone;
        m_Event = other.m_Event;
    }

    CAction::~CAction()
    {
        // 0x062fd540
        if (m_Event != nullptr)
            CloseHandle(m_Event);
    }

    void* CAction::operator new(size_t size)
    {
        // 0x062fd560: msvcrt malloc
        return malloc(size);
    }

    void CAction::operator delete(void* ptr)
    {
        // 0x062fd570: msvcrt free
        free(ptr);
    }

    bool __cdecl AddWork(CAction* work)
    {
        // 0x062fd580
        if (!work->IsDeleteWhenDone())
            work->SetEvent(CreateEventA(nullptr, FALSE, FALSE, nullptr));

        work->Run();

        if (work->IsDeleteWhenDone())
        {
            delete work;
            return true;
        }

        SetEvent(work->GetEvent());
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
