// The severity word that FDUMP takes as its first argument.
//
// dacom.dll formats the message from it ("%s(%d) : ERROR:General:%s", "... WARNING ...", "...
// NOTICE ..."); the low word is the severity, 0x100000 the "General" category every caller in the
// game uses. The enumerator names are the port's.
//
// Retail: dacom.dll, FDUMP.

#pragma once

#include <stdarg.h>
#include <stdio.h>

enum FdumpSeverity : int
{
    FDUMP_FATAL   = 0x100000,
    FDUMP_ERROR   = 0x100001,
    FDUMP_WARNING = 0x100002,
    FDUMP_NOTICE  = 0x100003,
    FDUMP_TRACE1  = 0x100004,
};

// The FDUMP format of a severity, "%s(%d) : <SEVERITY>:General:%s" (file, line, message), as each
// module picks it before calling FDUMP. Any other word gets the NOTICE text.
inline const char* FdumpFormat(int severity)
{
    switch (severity)
    {
    case FDUMP_FATAL:
        return "%s(%d) : FATAL:General:%s";
    case FDUMP_ERROR:
        return "%s(%d) : ERROR:General:%s";
    case FDUMP_WARNING:
        return "%s(%d) : WARNING:General:%s";
    case FDUMP_TRACE1:
        return "%s(%d) : TRACE_1:General:%s";
    default:
        return "%s(%d) : NOTICE:General:%s";
    }
}

// _vsnprintf(buffer, 0x2000, format, ...) and return buffer: the message text a module hands to
// FDUMP. Every caller passes a stack buffer of 0x2000 bytes or more. No terminator is forced, so the
// text is left unterminated when it fills all 0x2000 bytes. The original has a copy in each module:
// dacom FUN_065b27e0, Deformable2 FUN_065f28b0, EngBase FUN_06611d80, flmaterials FUN_066f14c0, rp9
// FUN_06d168f0, SoundManager FUN_06ee71c0, SoundStreamer FUN_06ef2910, system FUN_06f11480, ximage
// FUN_06f81a40, alchemy FUN_06244f60, Common FUN_06306fe0 (whose callers hand the text to
// OutputDebugStringA).
inline char* FormatFdumpText(char* buffer, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    _vsnprintf(buffer, 0x2000, format, args);
    va_end(args);
    return buffer;
}
