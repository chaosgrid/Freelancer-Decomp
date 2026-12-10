// The ErrorHandler: the backend of the FDUMP logging hook, writing each message to named log
// channels (files, or the virtual "$Text" and "$Window" sinks).
//
// Activate installs the hook and creates channels from the ini file's [Error] entries;
// Deactivate restores the previous hook. The declarations are in ErrorHandler.h.
//
// Retail: Common.dll, namespace ErrorHandler.

#include "Common/ErrorHandler.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/File.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

// Types and helpers local to this file.
namespace
{
    // The log-channel node.
    struct LogEntry
    {
        LogEntry* Next;
        bool Enabled;
        // FdumpHook matches it against (flags >> 4) unless -1.
        int LogID;
        // FdumpHook drops a call whose severity nibble is above it (unsigned compare); 100 by
        // default, the exe passes 7 (NewLog(path, -1, 7, ..)).
        int SeverityLimit;
        // Cached Enabled && (Text || Window || LogFile open); the gate FdumpHook reads.
        bool Active;
        // "$Text" virtual sink; FdumpHook upper-cases the line for such a channel when
        // severity <= 2.
        bool Text;
        bool Window;      // "$Window" virtual sink
        ::File LogFile;       // the exported File class (File.h)

        // Default-reset a freshly allocated node.
        void ResetDefaults();

        // (re)configure the node's name/routing.
        void Configure(char const* name, int id, int limit, bool flagText, bool flagWindow);

        // Closes the file before the member File is destroyed.
        ~LogEntry();
    };

    // Retail: 0x0630b0d0
    void LogEntry::ResetDefaults()
    {
        LogID = -1;
        SeverityLimit = 100;
        Active = false;
        Text = false;
        Window = false;
        Enabled = true;
    }

    // name[0]=='$' selects a virtual sink (DACOM stricmp) instead of opening a
    // real file ("wb"). Port-only: the original copies name into the 0x80-byte buffer with an
    // unbounded loop; here the copy stops at the buffer.
    // Retail: 0x0630b0f0
    void LogEntry::Configure(char const* name, int id, int limit, bool flagText,
                             bool flagWindow)
    {
        LogID = id;
        SeverityLimit = limit;
        Text = flagText;
        Window = flagWindow;
        LogFile.Close();
        if (name != nullptr)
        {
            if (name[0] == '$')
            {
                if (CallDacomStricmp(name, "$Text") == 0)
                    Text = true;
                else if (CallDacomStricmp(name, "$Window") == 0)
                    Window = true;
            }
            else
            {
                if (LogFile.IsOpen())
                    LogFile.Close();
                if (name[0] != '\0')
                {
                    LogFile.Close();
                    LogFile.SetName(name);
                    LogFile.SetHandle(fopen(LogFile.GetName(), "wb"));
                    if (LogFile.IsOpen())
                        LogFile.GetInfo();
                }
            }
        }
        Active = Enabled && (Text || Window || LogFile.IsOpen());
    }

    // The callers delete the node (operator delete after the destructor).
    // Retail: 0x0630b220
    LogEntry::~LogEntry()
    {
        LogFile.Close();
    }

    // Recomputes and returns a node's cached "effectively active" flag.
    bool LogEntryRefreshActive(LogEntry* e)
    {
        e->Active = e->Enabled && (e->Text || e->Window || e->LogFile.IsOpen());
        return e->Active;
    }

    LogEntry* g_ErrorLogListHead = nullptr;
    LogEntry* g_ErrorLogListTail = nullptr;
    void(__cdecl* g_PreviousFdump)(int, char const*, ...) = nullptr;
    // FdumpHook counts warnings and errors; Activate zeroes both. Nothing reads them back.
    int g_FdumpWarningCount = 0;
    int g_FdumpErrorCount = 0;

    // The default assert handler: g_ErrorAssertHandler is statically initialised to it and
    // Activate() leaves it installed when given a null handler.
    // Retail: 0x0630ab90
    int __cdecl AssertHandlerDefault(char const* text, char const* caption, bool ignoreIcon)
    {
        UINT style = ignoreIcon ? MB_ABORTRETRYIGNORE : (MB_ICONHAND | MB_ABORTRETRYIGNORE);
        return MessageBoxA(nullptr, text, caption, style);
    }

    int(__cdecl* g_ErrorAssertHandler)(char const*, char const*, bool) =
        &AssertHandlerDefault;
} // namespace

namespace ErrorHandler
{
    // Retail: 0x0630b320
    void* __cdecl NewLog(char const* name, int logID, int severityLimit, bool text, bool window)
    {
        // The original's operator new returns null on failure and the next read faults; here
        // it throws, so there is no null branch.
        LogEntry* e = new LogEntry;
        e->Next = nullptr;
        e->ResetDefaults();
        e->Configure(name, logID, severityLimit, text, window);

        if (!LogEntryRefreshActive(e))
        {
            delete e;
            return nullptr;
        }

        // The asymmetric insert of the original: non-$Window channels are pushed to the front
        // of the list; $Window channels are appended at the back. First-ever node becomes
        // both head and tail either way.
        if (!e->Window)
        {
            e->Next = g_ErrorLogListHead;
            if (g_ErrorLogListTail != nullptr)
            {
                g_ErrorLogListHead = e;
                return e;
            }
        }
        else if (g_ErrorLogListTail != nullptr)
        {
            g_ErrorLogListTail->Next = e;
        }
        if (g_ErrorLogListTail == nullptr)
            g_ErrorLogListHead = e;
        g_ErrorLogListTail = e;
        return e;
    }

    // Retail: 0x0630b460
    void __cdecl LogEnable(int logID)
    {
        for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->Next)
        {
            if (logID == -1 || e->LogID == logID)
            {
                e->Enabled = true;
                LogEntryRefreshActive(e);
            }
        }
    }

    // Retail: 0x0630b4b0
    void __cdecl LogDisable(int logID)
    {
        for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->Next)
        {
            if (logID == -1 || e->LogID == logID)
            {
                e->Enabled = false;
                e->Active = false;
            }
        }
    }

    // Retail: 0x0630b4e0
    bool __cdecl IsLogEnabled(int logID)
    {
        // No -1 wildcard here, unlike LogEnable/LogDisable.
        for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->Next)
        {
            if (e->LogID == logID)
                return LogEntryRefreshActive(e);
        }
        return false;
    }

    // Formats only while buffer[0] is still 0 (an empty result is re-formatted for the next
    // node), appends "\n" through a 0x200-byte buffer, and writes only to nodes with a FILE*.
    // Port-only: the original's format buffer is 0x100 bytes with an unbounded vsprintf; here it
    // formats into 0x400 bytes, truncated, identical for lines shorter than 0x100.
    // Retail: 0x0630b540
    void __cdecl LogComment(int logID, char const* format, ...)
    {
        char buffer[0x400];
        buffer[0] = '\0';

        for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->Next)
        {
            if (logID != -1 && e->LogID != logID)
                continue;
            if (!LogEntryRefreshActive(e))
                continue;

            if (buffer[0] == '\0')
            {
                va_list args;
                va_start(args, format);
                _vsnprintf(buffer, sizeof(buffer), format, args);
                va_end(args);
                buffer[sizeof(buffer) - 1] = '\0';
            }

            char const* line = buffer;
            char lineWithNewline[0x200];
            int const len = (int)strlen(buffer);
            if (len > 0 && buffer[len - 1] != '\n' &&
                (unsigned)(len + 1) < sizeof(lineWithNewline))
            {
                memcpy(lineWithNewline, buffer, len);
                lineWithNewline[len] = '\n';
                lineWithNewline[len + 1] = '\0';
                line = lineWithNewline;
            }

            if (!e->LogFile.IsOpen())
                continue;
            fwrite(line, 1, strlen(line), e->LogFile.GetHandle());
            fflush(e->LogFile.GetHandle());
        }
    }

    // Disables the LogID 0x52 nodes before freeing every node.
    // Retail: 0x0630b2a0
    void __cdecl Deactivate()
    {
        g_Fdump = g_PreviousFdump;
        g_PreviousFdump = nullptr;

        for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->Next)
        {
            if (e->LogID == 0x52)
            {
                e->Enabled = false;
                e->Active = false;
            }
        }

        LogEntry* e = g_ErrorLogListHead;
        while (e != nullptr)
        {
            LogEntry* nextEntry = e->Next;
            delete e;
            e = nextEntry;
        }
        g_ErrorLogListHead = nullptr;
        g_ErrorLogListTail = nullptr;
    }

    // Helpers local to this file.
    namespace
    {
        // Installed as FDUMP by Activate. The original returns 0; the FDUMP pointer type here
        // (DACOM.h) returns void.
        // Retail: 0x0630abd0
        void __cdecl FdumpHook(int flags, char const* format, ...)
        {
            // Severity is the signed low nibble of flags; 2 counts a warning, 1 an error.
            int const severity = (int)((unsigned)flags << 28) >> 28;
            unsigned const severityBits = (unsigned)severity;
            if (severityBits <= 2)
            {
                if (severity == 2)
                    ++g_FdumpWarningCount;
                if (severity == 1)
                    ++g_FdumpErrorCount;
            }

            for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->Next)
            {
                // The LogID route (flags >> 4, unless -1) and the unsigned severity limit.
                if (!e->Active)
                    continue;
                if (e->LogID != -1 && (flags >> 4) != e->LogID)
                    continue;
                if (severityBits > (unsigned)e->SeverityLimit)
                    continue;

                // Formatted per node into 0x400 bytes. Port-only: the original calls an
                // unbounded vsprintf into its 0x400-byte buffer; here it truncates
                // (docs/deviations.md "error log hook").
                char line[0x400];
                va_list args;
                va_start(args, format);
                _vsnprintf(line, sizeof(line), format, args);
                va_end(args);
                line[sizeof(line) - 1] = '\0';

                if (e->Text && severityBits <= 2)
                    _strupr(line);

                // "\n" appended through a 0x200-byte buffer when it fits.
                char const* out = line;
                char lineWithNewline[0x200];
                int const len = (int)strlen(line);
                if (len > 0 && line[len - 1] != '\n' &&
                    (unsigned)(len + 1) < sizeof(lineWithNewline))
                {
                    memcpy(lineWithNewline, line, len);
                    lineWithNewline[len] = '\n';
                    lineWithNewline[len + 1] = '\0';
                    out = lineWithNewline;
                }

                // Only a node with a FILE* is written.
                if (!e->LogFile.IsOpen())
                    continue;
                fwrite(out, 1, strlen(out), e->LogFile.GetHandle());
                fflush(e->LogFile.GetHandle());
            }
        }
    } // namespace

    // No null check of iniPath of its own.
    // Retail: 0x0630ad30
    void __cdecl Activate(char const* iniPath,
                           int (__cdecl* assertHandler)(char const*, char const*, bool))
    {
        g_PreviousFdump = g_Fdump;
        g_Fdump = &FdumpHook;
        if (assertHandler != nullptr)
            g_ErrorAssertHandler = assertHandler;
        g_FdumpWarningCount = 0;
        g_FdumpErrorCount = 0;

        INIReader reader;
        if (!reader.Open(iniPath, false) || !reader.ReadHeader())
            return;
        do
        {
            if (!reader.IsHeader("Error") || !reader.ReadValue())
                continue;

            do
            {
                if (!reader.IsValue("log"))
                    continue;

                // GetValueString(0) returns a shared static buffer that the GetValueFloat
                // calls below overwrite, so the name is copied into a local 128-byte buffer
                // first.
                char name[0x80];
                name[0] = '\0';
                char const* nameSource = reader.GetValueString(0);
                if (nameSource != nullptr)
                {
                    size_t nameLen = strlen(nameSource);
                    if (nameLen >= 0x80)
                        nameLen = 0x7f;
                    memcpy(name, nameSource, nameLen);
                    name[nameLen] = '\0';
                }
                // The original builds the node inline with the same steps NewLog takes, so
                // NewLog is called here.
                int logID = -1;
                int severityLimit = 100;
                if (!reader.IsValueEmpty(1))
                    logID = (int)(long long)reader.GetValueFloat(1);
                if (!reader.IsValueEmpty(2))
                    severityLimit = (int)(long long)reader.GetValueFloat(2);
                NewLog(name, logID, severityLimit, false, false);
            } while (reader.ReadValue());
        } while (reader.ReadHeader());
    }

    // format is the caller's; source / line / msgBuf are its substitutions.
    // Retail: 0x0630b680
    void __cdecl LogLastError(char const* source, int line, SeverityLevel severity,
                                 char* format, unsigned long errorCode)
    {
        char* msgBuf = nullptr;
        FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                            FORMAT_MESSAGE_IGNORE_INSERTS,
                        nullptr, errorCode, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                        (LPSTR)&msgBuf, 0, nullptr);

        int flags = (severity & 0xf) | 0x100000;
        g_Fdump(flags, format, source, line, msgBuf);

        LocalFree(msgBuf);
    }
}
