// Async: Common.dll's work-item interface; the work runs synchronously on the calling thread.
//
// No worker pool exists in retail either. Async::CAction is the work item, AddWork runs it once and
// deletes it when it asks to be. Defined in src/Game/Common/Core/Async.cpp.
//
// Retail: Common.dll, namespace Async.

#pragma once

#include "Exports.h"

#include <cstddef>
#include <windows.h>

namespace Async
{
    COMMON_API void __cdecl Startup();
    COMMON_API void __cdecl Shutdown();

    // The work item, run synchronously on the calling thread. Run() is the work body, which
    // AddWork runs once. m_DeleteWhenDone makes AddWork delete the action when it is done;
    // otherwise AddWork signals the Win32 event m_Event, which the destructor closes.
    struct COMMON_API CAction  // retail: Action
    {
    public:
        CAction(bool inDeleteWhenDone = false);
        CAction(CAction const& other);

        // Retail exports no copy assignment (VC6 never generated one); deleting it keeps the
        // compiler from generating and exporting one, and from declaring move members.
        CAction& operator=(CAction const&) = delete;

        // The work body AddWork runs.
        virtual void Run() = 0;
        virtual ~CAction();

        // Plain msvcrt malloc and free.
        static void* operator new(size_t size);
        static void operator delete(void* ptr);

    public:
        bool IsDeleteWhenDone() const { return m_DeleteWhenDone; }
        HANDLE GetEvent() const { return m_Event; }
        void SetEvent(HANDLE value) { m_Event = value; }

    private:
        bool m_DeleteWhenDone;
        HANDLE m_Event;
    };

    // Unless the action deletes itself when done, creates a fresh auto-reset, unsignaled event
    // into work->m_Event without looking at the old handle. Runs the work body synchronously,
    // then either deletes the action or signals the event. Always returns true.
    COMMON_API bool __cdecl AddWork(CAction* work);

    // Does nothing.
    COMMON_API void __cdecl DumpWorkQueue();
    // Returns 0; there is no queue.
    COMMON_API int __cdecl WorkQueueSize();
}
