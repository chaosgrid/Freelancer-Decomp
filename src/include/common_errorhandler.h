// ErrorHandler: retail's FDUMP backend, a set of named log channels that log_comment broadcasts
// formatted lines to.
//
// A channel is a real file or one of the virtual "$Text" / "$Window" sinks. activate() installs
// the subsystem as the process-wide dacom.h FDUMP hook and can seed channels from the "log = Name"
// lines of an ini file's [Error] section; deactivate() tears everything down and restores the
// previous FDUMP hook. Defined in src/Common/Core/common_errorhandler.cpp.
//
// Retail: Common.dll, namespace ErrorHandler.

#pragma once

#include "common_exports.h"

// ============================================================================
// ErrorHandler — retail's FDUMP backend. A small set of named "log" channels
// (real files, or the virtual "$Text"/"$Window" sinks) that log_comment()
// broadcasts formatted lines to. ErrorHandler::activate() installs this
// subsystem as the process-wide dacom.h FDUMP hook and optionally seeds
// channels from an ini file's [Error] "log = Name" lines; deactivate() tears
// everything down and restores whatever FDUMP was installed before.
// ============================================================================

// Retail's global severity enum -- the low nibble of an FDUMP flags word (log_last_error
// masks it with & 0xf and ORs in 0x100000). The only value passed to log_last_error in the
// retail binaries is 2, always with a "WARNING" format (freelancer.exe .text:005661f9,
// 00566a2a, 00566ae2, 00573c4c); 1 is the nibble every "*** ERROR" FDUMP uses (0x100001).
// The enumerator names are the port's.
enum SeverityLevel
{
    SEVERITY_LEVEL_ERROR = 1,
    SEVERITY_LEVEL_WARNING = 2
};

namespace ErrorHandler
{
    // 0x0630ad30. Installs the FDUMP hook
    // (LAB_0630abd0, common_errorhandler.cpp FdumpHook): each FDUMP call goes to every
    // active channel whose LogId is -1 or equals flags >> 4 and whose severity limit
    // is not below the flags' low nibble. A non-null AssertHandler is stored into
    // PTR_LAB_063ed214 (common_errorhandler.cpp g_ErrorAssertHandler, default = the
    // MessageBoxA wrapper LAB_0630ab90); retail Common never reads that pointer back.
    // retail: activate
    COMMON_API void __cdecl Activate(char const* iniPath,
                                      int (__cdecl* assertHandler)(char const*, char const*, bool));
    COMMON_API void __cdecl Deactivate();  // retail: deactivate

    // 0x0630b320. Name[0]=='$' selects a virtual sink
    // ("$Text"/"$Window") instead of opening a real file for write ("wb"). Returns an
    // opaque handle (nullptr when the channel ends up with no sink); there is no
    // by-handle free, only deactivate(). SeverityLimit: the FDUMP hook drops calls whose
    // severity nibble is above it (the exe passes 7). Retail's insertion rule is
    // asymmetric: non-$Window channels are pushed to the front of the internal list,
    // $Window channels are appended at the back.
    // retail: new_log
    COMMON_API void* __cdecl NewLog(char const* name, int logID, int severityLimit,
                                      bool text, bool window);

    // 0x0630b460 / 0x0630b4b0. LogId == -1 means "all channels".
    COMMON_API void __cdecl LogEnable(int logID);  // retail: log_enable
    COMMON_API void __cdecl LogDisable(int logID);  // retail: log_disable
    // 0x0630b4e0. Unlike log_enable/log_disable, -1 is NOT special here --
    // it only matches a channel literally registered with LogId == -1.
    COMMON_API bool __cdecl IsLogEnabled(int logID);  // retail: is_log_enabled
    // 0x0630b540. Formats once, writes the (newline-terminated) result to
    // the file of every active channel whose LogId equals LogId (LogId -1: every channel).
    COMMON_API void __cdecl LogComment(int logID, char const* format, ...);  // retail: log_comment

    // 0x0630b680. Win32 GetLastError()-style helper: formats
    // ErrorCode via FormatMessageA (FORMAT_MESSAGE_ALLOCATE_BUFFER|FROM_SYSTEM|
    // IGNORE_INSERTS, neutral/default language), then calls
    // FDUMP((Severity & 0xf) | 0x100000, Format, Source, Line, <formatted message>)
    // and LocalFree()s the FormatMessage buffer. `Format` is the caller-supplied
    // printf-style template (e.g. "%s(%d) : *** ERROR: ...: %s") -- Source/Line are
    // its first two substitutions, the Win32 message text is the third. Retail's
    // signature is ?log_last_error@ErrorHandler@@YAXPBDHW4SeverityLevel@@PADK@Z: the
    // severity is the global enum SeverityLevel (only ever masked with & 0xf) and the
    // format is a non-const char*.
    // retail: log_last_error
    COMMON_API void __cdecl LogLastError(char const* source, int line, SeverityLevel severity,
                                            char* format, unsigned long errorCode);
}
