// The Async work-item service: AddWork runs an Action on the calling thread at once, so the
// "asynchronous" queue never holds anything.
//
// Startup and Shutdown only count references. Without m_DeleteWhenDone the Action keeps an event
// that AddWork signals after the run, for a caller that waits on it. DumpWorkQueue and
// WorkQueueSize are empty stubs. The declarations are in Async.h.
//
// Retail: Common.dll, namespace Async.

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
        ++g_AsyncRefcount;
    }

    // Retail: 0x062fd5e0
    void __cdecl Shutdown()
    {
        --g_AsyncRefcount;
    }

    // Retail: 0x062fd400
    CAction::CAction(bool inDeleteWhenDone)
    {
        m_DeleteWhenDone = inDeleteWhenDone;
        m_Event = nullptr;
    }

    // Copies both fields, the event handle included.
    // Retail: 0x062fd420
    CAction::CAction(CAction const& other)
    {
        m_DeleteWhenDone = other.m_DeleteWhenDone;
        m_Event = other.m_Event;
    }

    // Retail: 0x062fd540
    CAction::~CAction()
    {
        if (m_Event != nullptr)
            CloseHandle(m_Event);
    }

    // Retail: 0x062fd560
    void* CAction::operator new(size_t size)
    {
        return malloc(size);
    }

    // Retail: 0x062fd570
    void CAction::operator delete(void* ptr)
    {
        free(ptr);
    }

    // Retail: 0x062fd580
    bool __cdecl AddWork(CAction* work)
    {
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

    // Retail: 0x062a8920
    void __cdecl DumpWorkQueue()
    {
    }

    // Retail: 0x06325390
    int __cdecl WorkQueueSize()
    {
        return 0;
    }
}
