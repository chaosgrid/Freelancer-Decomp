// ErrorHandler: the FDUMP backend, a set of named log channels that LogComment broadcasts
// formatted lines to.
//
// A channel is a real file or one of the virtual "$Text" / "$Window" sinks. Activate() installs
// the subsystem as the process-wide DACOM.h FDUMP hook and can seed channels from the "log = Name"
// lines of an ini file's [Error] section; Deactivate() tears everything down and restores the
// previous FDUMP hook. Defined in src/Game/Common/Core/ErrorHandler.cpp.
//
// Retail: Common.dll, namespace ErrorHandler.

#pragma once

#include "Exports.h"

// The global severity enum -- the low nibble of an FDUMP flags word (LogLastError masks it with
// & 0xf and ORs in 0x100000). The only value the game passes to LogLastError is 2, always with a
// "WARNING" format; 1 is the nibble every "*** ERROR" FDUMP uses (0x100001). The enumerator
// names are the port's.
enum SeverityLevel
{
    SEVERITY_LEVEL_ERROR = 1,
    SEVERITY_LEVEL_WARNING = 2
};

namespace ErrorHandler
{
    // Installs the FDUMP hook (FdumpHook in ErrorHandler.cpp): each FDUMP call goes to every
    // active channel whose LogID is -1 or equals flags >> 4 and whose severity limit is not
    // below the flags' low nibble. A non-null assertHandler is stored into
    // g_ErrorAssertHandler (default: a MessageBoxA wrapper); nothing in Common reads that
    // pointer back.
    // retail: activate
    COMMON_API void __cdecl Activate(char const* iniPath,
                                      int (__cdecl* assertHandler)(char const*, char const*, bool));
    COMMON_API void __cdecl Deactivate();  // retail: deactivate

    // name[0]=='$' selects a virtual sink
    // ("$Text"/"$Window") instead of opening a real file for write ("wb"). Returns an
    // opaque handle (nullptr when the channel ends up with no sink); there is no
    // by-handle free, only Deactivate(). severityLimit: the FDUMP hook drops calls whose
    // severity nibble is above it (the exe passes 7). The insertion rule is asymmetric:
    // non-$Window channels are pushed to the front of the internal list, $Window channels
    // are appended at the back.
    // retail: new_log
    COMMON_API void* __cdecl NewLog(char const* name, int logID, int severityLimit,
                                      bool text, bool window);

    // logID == -1 means "all channels".
    COMMON_API void __cdecl LogEnable(int logID);  // retail: log_enable
    COMMON_API void __cdecl LogDisable(int logID);  // retail: log_disable
    // Unlike LogEnable/LogDisable, -1 is NOT special here --
    // it only matches a channel literally registered with LogID == -1.
    COMMON_API bool __cdecl IsLogEnabled(int logID);  // retail: is_log_enabled
    // Formats once, writes the (newline-terminated) result to
    // the file of every active channel whose LogID equals logID (logID -1: every channel).
    COMMON_API void __cdecl LogComment(int logID, char const* format, ...);  // retail: log_comment

    // Win32 GetLastError()-style helper: formats
    // errorCode via FormatMessageA (FORMAT_MESSAGE_ALLOCATE_BUFFER|FROM_SYSTEM|
    // IGNORE_INSERTS, neutral/default language), then calls
    // FDUMP((severity & 0xf) | 0x100000, format, source, line, <formatted message>)
    // and LocalFree()s the FormatMessage buffer. `format` is the caller-supplied
    // printf-style template (e.g. "%s(%d) : *** ERROR: ...: %s") -- source/line are
    // its first two substitutions, the Win32 message text is the third. The severity is
    // only ever masked with & 0xf, and the format is a non-const char* as in the original.
    // retail: log_last_error
    COMMON_API void __cdecl LogLastError(char const* source, int line, SeverityLevel severity,
                                            char* format, unsigned long errorCode);
}
