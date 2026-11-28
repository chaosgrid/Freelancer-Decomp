// The severity word that FDUMP takes as its first argument.
//
// dacom.dll formats the message from it ("%s(%d) : ERROR:General:%s", "... WARNING ...", "...
// NOTICE ..."); the low word is the severity, 0x100000 the "General" category every caller in the
// game uses. The enumerator names are the port's.
//
// Retail: dacom.dll, FDUMP.

#pragma once

enum EFdumpSeverity : int
{
    kFdumpFatal   = 0x100000,
    kFdumpError   = 0x100001,
    kFdumpWarning = 0x100002,
    kFdumpNotice  = 0x100003,
    kFdumpTrace1  = 0x100004,
};
