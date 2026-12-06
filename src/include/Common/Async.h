// Async: Common.dll's work-item interface; the work runs synchronously on the calling thread.
//
// No worker pool exists in retail either. Async::Action is the work item, AddWork runs it once and
// deletes it when it asks to be. Defined in src/Game/Common/Core/Async.cpp.
//
// Retail: Common.dll, namespace Async.

#pragma once

#include "Exports.h"

#include <cstddef>
#include <windows.h> // HANDLE

namespace Async
{
    COMMON_API void __cdecl Startup();
    COMMON_API void __cdecl Shutdown();

    // Async::Action -- Common.dll's "async" work item is actually executed synchronously
    // on the calling thread (no worker pool exists in retail either).
    // ??_7Action@Async@@6B@ (.rdata:063a2268) has two slots: [0] MSVCRT purecall
    // (.text:06391fb0) -- the work body, which AddWork runs once (`CALL [EAX]` at 062fd5a1);
    // retail exports no name for it -- and [1] the scalar deleting destructor
    // (.text:062fd450, raw bytes in the listing). Fields: the byte at +0x04 (ctor argument,
    // default false per the default constructor closure 0x062fd440) makes AddWork delete the
    // action when it is done; +0x08 is the Win32 event AddWork signals otherwise, closed by
    // the destructor (0x062fd540).
    // Retail size 0xc.
    struct COMMON_API CAction  // retail: Action
    {
    public:
        CAction(bool inDeleteWhenDone = false); // 0x062fd400 ??0Action@Async@@QAE@_N@Z
        CAction(CAction const& other);             // 0x062fd420 ??0Action@Async@@QAE@ABU01@@Z

        // Retail exports no copy assignment (VC6 never generated one); deleting it keeps the
        // compiler from generating and exporting one, and from declaring move members.
        CAction& operator=(CAction const&) = delete;

        virtual void Run() = 0;    // +0x00  formerly Slot00: the work body AddWork runs
        virtual ~CAction();         // +0x04  0x062fd540 ??1Action@Async@@UAE@XZ

        // ??2/??3Action@Async: a bare jump to msvcrt malloc / free (0x062fd560 / 0x062fd570,
        // ICF-shared with GoodDesc, IAction, StateMachineMessage, FmtStr::Val).
        static void* operator new(size_t size);
        static void operator delete(void* ptr);

    public:
        bool IsDeleteWhenDone() const { return m_DeleteWhenDone; }
        HANDLE GetEvent() const { return m_Event; }
        void SetEvent(HANDLE value) { m_Event = value; }

    private:
        bool m_DeleteWhenDone; // +0x04
        HANDLE m_Event;        // +0x08
    };

    // 0x062fd580 ?AddWork@Async@@YA_NPAUAction@1@@Z. Unless the action deletes itself when
    // done, creates a fresh auto-reset, unsignaled event into Work->m_Event (unconditionally --
    // retail does not look at the old handle). Runs the work body synchronously, then either
    // deletes the action (vtable+4, the scalar deleting destructor, flag 1) or signals the
    // event. Always returns true.
    COMMON_API bool __cdecl AddWork(CAction* work);

    // 0x062a8920 ?DumpWorkQueue@Async@@YAXXZ: a bare RET (ICF-shared with a dozen empty bodies).
    COMMON_API void __cdecl DumpWorkQueue();
    // 0x06325390 ?WorkQueueSize@Async@@YAHXZ: `XOR EAX,EAX; RET` -- there is no queue.
    COMMON_API int __cdecl WorkQueueSize();
}
