// The Dr. Watson (dw15.exe) shared-memory block: the crash filters of freelancer.exe
// (ClientCrashFilter, Client/Core/Main.cpp) and FLServer.exe (CrashFilter, CrashReport.cpp) map
// it and hand dw15 the mapping as "-x -s <mapping>".
//
// Member names follow the dw15 SDK's where the use agrees (the wait loop is its sample loop:
// wait on EventAlive, then poll EventDone; signal EventDone under the mutex when dw15 stops
// pinging). The string sizes are the gaps between the members written; the members never
// written are Field<offset>.
//
// Port-only: stands in for the dw15 SDK header, which the Windows SDK does not ship.

#pragma once

#include <stddef.h>
#include <windows.h>

struct DwSharedMem
{
    DWORD Size;                           // +0x00 0x1c50
    DWORD ProcessID;                      // +0x04
    DWORD ThreadID;                       // +0x08
    void* ExceptionAddress;               // +0x0c
    EXCEPTION_POINTERS* ExceptionPointers; // +0x10
    HANDLE EventDone;                     // +0x14 polled after EventAlive; set when giving up
    DWORD Field18;                        // +0x18
    HANDLE EventAlive;                    // +0x1c dw15's ping, waited on for 20 s
    HANDLE Mutex;                         // +0x20
    HANDLE Process;                       // +0x24 DuplicateHandle of this process, inheritable
    DWORD BehaviorFlags;                  // +0x28 0x100
    DWORD Result;                         // +0x2c read back: 0x10 = continue the search
    DWORD Field30;                        // +0x30
    DWORD OfferFlags;                     // +0x34 1
    DWORD Field38;                        // +0x38
    DWORD LetRunFlags;                    // +0x3c 0x10
    DWORD Field40;                        // +0x40
    DWORD Field44;                        // +0x44
    wchar_t FormalAppName[0x38];          // +0x48 the crash filter's application name
    wchar_t ModuleFileName[0x104];        // +0xb8 GetModuleFileNameA, widened
    // +0x2c0..+0x103f never written (zero-filled mapping): the SDK's message / server /
    // LCID-key strings.
    unsigned char Field2C0[0x1040 - 0x2c0];
    char PidRegKey[0x104];                // +0x1040 the DigitalProductID value's path
    DWORD LcidUI;                         // +0x1144 LangID + 0x400
    char RegSubPath[0xc8];                // +0x1148 "Microsoft\PCHealth\ErrorReporting\DW"
    wchar_t DotDataDlls[0x104];           // +0x1210 L"common.dll"
    wchar_t AdditionalFiles[(0x1c50 - 0x1418) / 2]; // +0x1418 the '|'-separated report files
};

static_assert(sizeof(DwSharedMem) == 0x1c50, "dw15 shared block 0x1c50");
static_assert(offsetof(DwSharedMem, ExceptionAddress) == 0xc, "ExceptionAddress +0xc");
static_assert(offsetof(DwSharedMem, EventDone) == 0x14, "EventDone +0x14");
static_assert(offsetof(DwSharedMem, EventAlive) == 0x1c, "EventAlive +0x1c");
static_assert(offsetof(DwSharedMem, Mutex) == 0x20, "Mutex +0x20");
static_assert(offsetof(DwSharedMem, Process) == 0x24, "Process +0x24");
static_assert(offsetof(DwSharedMem, BehaviorFlags) == 0x28, "BehaviorFlags +0x28");
static_assert(offsetof(DwSharedMem, Result) == 0x2c, "Result +0x2c");
static_assert(offsetof(DwSharedMem, OfferFlags) == 0x34, "OfferFlags +0x34");
static_assert(offsetof(DwSharedMem, LetRunFlags) == 0x3c, "LetRunFlags +0x3c");
static_assert(offsetof(DwSharedMem, FormalAppName) == 0x48, "FormalAppName +0x48");
static_assert(offsetof(DwSharedMem, ModuleFileName) == 0xb8, "ModuleFileName +0xb8");
static_assert(offsetof(DwSharedMem, PidRegKey) == 0x1040, "PidRegKey +0x1040");
static_assert(offsetof(DwSharedMem, LcidUI) == 0x1144, "LcidUI +0x1144");
static_assert(offsetof(DwSharedMem, RegSubPath) == 0x1148, "RegSubPath +0x1148");
static_assert(offsetof(DwSharedMem, DotDataDlls) == 0x1210, "DotDataDlls +0x1210");
static_assert(offsetof(DwSharedMem, AdditionalFiles) == 0x1418, "AdditionalFiles +0x1418");
