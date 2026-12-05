// The ErrorHandler: the backend of the FDUMP logging hook, writing each message to named log
// channels (files, or the virtual "$Text" and "$Window" sinks).
//
// activate installs the hook and creates channels from the ini file's [Error] entries;
// deactivate restores the previous hook. The declarations are in ErrorHandler.h.
//
// Retail: Common.dll (0630ab90..0630b6e0).

#include "Common/ErrorHandler.h"
#include "Common/INIReader.h"  // INI_Reader (activate)
#include "Common/CmnMisc.h"
#include "Common/File.h"    // File (the log node's embedded file)
#include "DACOM/DACOM.h"       // FDUMP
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
    // The log-channel node, sizeof 0xA0 (operator new(0xa0) in new_log and activate).
    struct LogEntry
    {
        LogEntry* m_Next;   // +0x00
        bool m_Enabled;    // +0x04
        int m_LogID;         // +0x08  FdumpHook matches it against (Flags >> 4) unless -1
        int m_SeverityLimit; // +0x0C  FdumpHook drops a call whose severity nibble is
                           //        above it (unsigned compare); 100 by default, the exe
                           //        passes 7 (new_log(path, -1, 7, ..))
        bool m_Active;      // +0x10  cached bEnabled && (bText||bWindow||File.Handle);
                           //        the gate FdumpHook reads
        bool m_Text;        // +0x11  "$Text" virtual sink; FdumpHook upper-cases the line
                           //        for such a channel when severity <= 2
        bool m_Window;      // +0x12  "$Window" virtual sink
        ::File m_File;       // +0x14  the exported File class (File.h);
                           //        File.Handle is node +0x94

        // FUN_0630b0d0: default-reset a freshly allocated node.
        void ResetDefaults();

        // FUN_0630b0f0: (re)configure the node's name/routing.
        void Configure(char const* name, int id, int limit, bool flagText, bool flagWindow);

        // FUN_0630b220: closes the file before the member File is destroyed.
        ~LogEntry();
    };

    // FUN_0630b0d0
    void LogEntry::ResetDefaults()
    {
        m_LogID = -1;
        m_SeverityLimit = 100;
        m_Active = false;
        m_Text = false;
        m_Window = false;
        m_Enabled = true;
    }

    // FUN_0630b0f0. Name[0]=='$' selects a virtual sink (DACOM stricmp) instead of opening a
    // real file ("wb"). Deviation: retail copies Name into the 0x80-byte buffer with an
    // unbounded loop; the port stops at the buffer.
    void LogEntry::Configure(char const* name, int id, int limit, bool flagText,
                             bool flagWindow)
    {
        m_LogID = id;
        m_SeverityLimit = limit;
        m_Text = flagText;
        m_Window = flagWindow;
        m_File.Close();
        if (name != nullptr)
        {
            if (name[0] == '$')
            {
                if (CallDacomStricmp(name, "$Text") == 0)
                    m_Text = true;
                else if (CallDacomStricmp(name, "$Window") == 0)
                    m_Window = true;
            }
            else
            {
                if (m_File.m_Handle != nullptr)
                    m_File.Close();
                if (name[0] != '\0')
                {
                    m_File.Close();
                    size_t index = 0;
                    for (; index < sizeof(m_File.m_Name) - 1 && name[index] != '\0'; ++index)
                        m_File.m_Name[index] = name[index];
                    m_File.m_Name[index] = '\0';
                    m_File.m_Handle = fopen(m_File.m_Name, "wb");
                    if (m_File.m_Handle != nullptr)
                        m_File.GetInfo();
                }
            }
        }
        m_Active = m_Enabled && (m_Text || m_Window || m_File.m_Handle != nullptr);
    }

    // FUN_0630b220. The callers delete the node (operator delete after the destructor).
    LogEntry::~LogEntry()
    {
        m_File.Close();
    }

    // Recomputes and returns a node's cached "effectively active" flag. No function of its own in
    // the original: written out inside the cdecl exports new_log (0630b320), log_enable
    // (0630b460), is_log_enabled (0630b4e0, 0630b503..0630b52d) and log_comment (0630b540).
    bool LogEntryRefreshActive(LogEntry* e)
    {
        e->m_Active = e->m_Enabled && (e->m_Text || e->m_Window || e->m_File.m_Handle != nullptr);
        return e->m_Active;
    }

    LogEntry* g_ErrorLogListHead = nullptr;  // DAT_063fcf28
    LogEntry* g_ErrorLogListTail = nullptr;  // DAT_063fcf2c
    void(__cdecl* g_PreviousFdump)(int, char const*, ...) = nullptr;  // DAT_063fcf38
    // DAT_063fcf30 / DAT_063fcf34: FdumpHook counts warnings and errors; activate zeroes both.
    // Retail never reads them back.
    int g_FdumpWarningCount = 0;
    int g_FdumpErrorCount = 0;

    // LAB_0630ab90, the default AssertHandler: PTR_LAB_063ed214 is statically initialised to it
    // and activate() leaves it installed when given a null handler.
    int __cdecl AssertHandlerDefault(char const* text, char const* caption, bool ignoreIcon)
    {
        UINT style = ignoreIcon ? MB_ABORTRETRYIGNORE : (MB_ICONHAND | MB_ABORTRETRYIGNORE);
        return MessageBoxA(nullptr, text, caption, style);
    }

    int(__cdecl* g_ErrorAssertHandler)(char const*, char const*, bool) =
        &AssertHandlerDefault;  // PTR_LAB_063ed214
} // namespace

namespace ErrorHandler
{
    void* __cdecl NewLog(char const* name, int logID, int severityLimit, bool text, bool window)
    {
        // 0xab320. Retail's operator new returns null on failure and the next read faults; the
        // port's throws, so there is no null branch.
        LogEntry* e = new LogEntry;
        e->m_Next = nullptr;
        e->ResetDefaults();
        e->Configure(name, logID, severityLimit, text, window);

        if (!LogEntryRefreshActive(e))
        {
            delete e;
            return nullptr;
        }

        // Retail's asymmetric insert: non-$Window channels are pushed to the front of
        // the list; $Window channels are appended at the back. First-ever node becomes
        // both head and tail either way.
        if (!e->m_Window)
        {
            e->m_Next = g_ErrorLogListHead;
            if (g_ErrorLogListTail != nullptr)
            {
                g_ErrorLogListHead = e;
                return e;
            }
        }
        else if (g_ErrorLogListTail != nullptr)
        {
            g_ErrorLogListTail->m_Next = e;
        }
        if (g_ErrorLogListTail == nullptr)
            g_ErrorLogListHead = e;
        g_ErrorLogListTail = e;
        return e;
    }

    void __cdecl LogEnable(int logID)
    {
        // 0xab460
        for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->m_Next)
        {
            if (logID == -1 || e->m_LogID == logID)
            {
                e->m_Enabled = true;
                LogEntryRefreshActive(e);
            }
        }
    }

    void __cdecl LogDisable(int logID)
    {
        // 0xab4b0
        for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->m_Next)
        {
            if (logID == -1 || e->m_LogID == logID)
            {
                e->m_Enabled = false;
                e->m_Active = false;
            }
        }
    }

    bool __cdecl IsLogEnabled(int logID)
    {
        // 0xab4e0. No -1 wildcard here, unlike log_enable/log_disable.
        for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->m_Next)
        {
            if (e->m_LogID == logID)
                return LogEntryRefreshActive(e);
        }
        return false;
    }

    void __cdecl LogComment(int logID, char const* format, ...)
    {
        // FUN_0630b540. Retail formats only while Buffer[0] is still 0 (an empty result is
        // re-formatted for the next node), appends "\n" through a 0x200-byte buffer, and writes
        // only to nodes with a FILE*. Deviation: retail's format buffer is 0x100 bytes with an
        // unbounded vsprintf; the port formats into 0x400 bytes, truncated, identical for lines
        // shorter than 0x100.
        char buffer[0x400];
        buffer[0] = '\0';

        for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->m_Next)
        {
            if (logID != -1 && e->m_LogID != logID)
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

            if (e->m_File.m_Handle == nullptr)
                continue;
            fwrite(line, 1, strlen(line), e->m_File.m_Handle);
            fflush(e->m_File.m_Handle);
        }
    }

    void __cdecl Deactivate()
    {
        // FUN_0630b2a0. Retail disables the LogId 0x52 nodes before freeing every node.
        g_Fdump = g_PreviousFdump;
        g_PreviousFdump = nullptr;

        for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->m_Next)
        {
            if (e->m_LogID == 0x52)
            {
                e->m_Enabled = false;
                e->m_Active = false;
            }
        }

        LogEntry* e = g_ErrorLogListHead;
        while (e != nullptr)
        {
            LogEntry* nextEntry = e->m_Next;
            delete e;
            e = nextEntry;
        }
        g_ErrorLogListHead = nullptr;
        g_ErrorLogListTail = nullptr;
    }

    // Helpers local to this file.
    namespace
    {
        // LAB_0630abd0, installed as FDUMP by activate. Retail returns 0 in EAX; the port's
        // FDUMP pointer type (DACOM.h) is void.
        void __cdecl FdumpHook(int flags, char const* format, ...)
        {
            // Severity is the signed low nibble of Flags; 2 counts a warning, 1 an error.
            int const severity = (int)((unsigned)flags << 28) >> 28;
            unsigned const severityBits = (unsigned)severity;
            if (severityBits <= 2)
            {
                if (severity == 2)
                    ++g_FdumpWarningCount;
                if (severity == 1)
                    ++g_FdumpErrorCount;
            }

            for (LogEntry* e = g_ErrorLogListHead; e != nullptr; e = e->m_Next)
            {
                // The LogId route (Flags >> 4, unless -1) and the unsigned severity limit.
                if (!e->m_Active)
                    continue;
                if (e->m_LogID != -1 && (flags >> 4) != e->m_LogID)
                    continue;
                if (severityBits > (unsigned)e->m_SeverityLimit)
                    continue;

                // Formatted per node into 0x400 bytes. Retail (0630ac52) calls an unbounded
                // vsprintf into its 0x400-byte buffer; the port truncates (safety fix,
                // docs/deviations.md "error log hook").
                char line[0x400];
                va_list args;
                va_start(args, format);
                _vsnprintf(line, sizeof(line), format, args);
                va_end(args);
                line[sizeof(line) - 1] = '\0';

                if (e->m_Text && severityBits <= 2)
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
                if (e->m_File.m_Handle == nullptr)
                    continue;
                fwrite(out, 1, strlen(out), e->m_File.m_Handle);
                fflush(e->m_File.m_Handle);
            }
        }
    } // namespace

    void __cdecl Activate(char const* iniPath,
                           int (__cdecl* assertHandler)(char const*, char const*, bool))
    {
        // FUN_0630ad30. No null check of IniPath of its own.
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

                // get_value_string(0) returns a shared static buffer (DAT_06401350)
                // that the get_value_float calls below overwrite, so retail copies
                // the name into a local 128-byte buffer first.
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
                // Retail builds the node inline with the same steps new_log takes
                // (FUN_0630b6e0 is the $Window append), so the port calls new_log.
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

    void __cdecl LogLastError(char const* source, int line, SeverityLevel severity,
                                 char* format, unsigned long errorCode)
    {
        // FUN_0630b680. Format is the caller's; Source / Line / MsgBuf are its substitutions.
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
