// The list server's log. Console output goes through WriteConsoleW so that names in any script
// show as they are; when the output is redirected the UTF-8 bytes are written unchanged.
//
// Port-only: the original game has no list server program.

#include "LsLog.h"

#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

namespace
{
    const size_t MAX_EARLY_LINES = 64;

    CRITICAL_SECTION g_LogLock;
    bool g_LogLockReady = false;

    // Guarded by g_LogLock.
    HANDLE g_LogFile = INVALID_HANDLE_VALUE;
    std::string g_LogPath;
    unsigned long long g_LogMaxBytes = 0;
    unsigned long long g_LogBytes = 0;          // size of the current file
    bool g_LogOpened = false;
    std::vector<std::string> g_EarlyLines;      // lines written before OpenLog
    DWORD g_EventSecondStart = 0;
    unsigned long g_EventLines = 0;             // event lines written in the current second
    unsigned long g_EventsLeftOut = 0;          // event lines left out in the current second

    void EnsureLock()
    {
        // The first line is written by the main thread before any other thread exists.
        if (!g_LogLockReady)
        {
            InitializeCriticalSection(&g_LogLock);
            g_LogLockReady = true;
        }
    }

    void WriteConsoleLine(const std::string& line)
    {
        const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        DWORD written = 0;
        if (GetConsoleMode(output, &mode))
        {
            const int count = MultiByteToWideChar(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), nullptr, 0);
            std::wstring wide(count > 0 ? count : 0, L'\0');
            if (count > 0)
                MultiByteToWideChar(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), &wide[0], count);
            WriteConsoleW(output, wide.data(), static_cast<DWORD>(wide.size()), &written, nullptr);
        }
        else
        {
            WriteFile(output, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
        }
    }

    // The file renamed to <file>.old and a new one started. When the rename fails the file is
    // emptied instead, so that the log never takes more than two files of the limit.
    void RotateFile()
    {
        CloseHandle(g_LogFile);
        const std::string old = g_LogPath + ".old";
        MoveFileExA(g_LogPath.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING);
        g_LogFile = CreateFileA(g_LogPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
        g_LogBytes = 0;
    }

    void WriteFileLine(const std::string& line)
    {
        if (g_LogFile == INVALID_HANDLE_VALUE)
            return;
        if (g_LogMaxBytes != 0 && g_LogBytes + line.size() > g_LogMaxBytes)
            RotateFile();
        if (g_LogFile == INVALID_HANDLE_VALUE)
            return;
        DWORD written = 0;
        WriteFile(g_LogFile, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
        g_LogBytes += written;
    }

    // Writes text with the time stamp; the caller holds g_LogLock.
    void WriteStamped(const char* text)
    {
        SYSTEMTIME time;
        GetLocalTime(&time);
        char stamp[32];
        _snprintf_s(stamp, _TRUNCATE, "%04u-%02u-%02u %02u:%02u:%02u ", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute,
                    time.wSecond);
        const std::string line = std::string(stamp) + text + "\r\n";
        WriteConsoleLine(line);
        if (g_LogFile != INVALID_HANDLE_VALUE)
            WriteFileLine(line);
        else if (!g_LogOpened && g_EarlyLines.size() < MAX_EARLY_LINES)
            g_EarlyLines.push_back(line);
    }

    // Ends the budget's second when it is over, with one line for the event lines left out; the
    // caller holds g_LogLock.
    void EndEventSecond(DWORD now, bool force)
    {
        if (!force && now - g_EventSecondStart < 1000)
            return;
        if (g_EventsLeftOut != 0)
        {
            char text[128];
            _snprintf_s(text, _TRUNCATE, "%lu event lines left out (budget %lu a second)", g_EventsLeftOut, EVENT_LINES_PER_SECOND);
            WriteStamped(text);
        }
        g_EventSecondStart = now;
        g_EventLines = 0;
        g_EventsLeftOut = 0;
    }

    // text cut to maxBytes on a UTF-8 character boundary, "..." appended when cut.
    void CutText(char* text, size_t maxBytes)
    {
        if (strlen(text) <= maxBytes)
            return;
        size_t length = maxBytes - 3;
        while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xc0) == 0x80)
            --length;
        strcpy_s(text + length, 4, "...");
    }
}

bool OpenLog(const char* path, unsigned long long maxBytes)
{
    EnsureLock();
    EnterCriticalSection(&g_LogLock);
    g_LogOpened = true;
    bool result = true;
    if (path != nullptr && path[0] != 0)
    {
        g_LogPath = path;
        g_LogMaxBytes = maxBytes;
        g_LogFile = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (g_LogFile == INVALID_HANDLE_VALUE)
        {
            result = false;
        }
        else
        {
            LARGE_INTEGER size = {};
            GetFileSizeEx(g_LogFile, &size);
            g_LogBytes = static_cast<unsigned long long>(size.QuadPart);
            for (const std::string& line : g_EarlyLines)
                WriteFileLine(line);
        }
    }
    g_EarlyLines.clear();
    LeaveCriticalSection(&g_LogLock);
    return result;
}

void CloseLog()
{
    EnsureLock();
    EnterCriticalSection(&g_LogLock);
    EndEventSecond(GetTickCount(), true);
    if (g_LogFile != INVALID_HANDLE_VALUE)
        CloseHandle(g_LogFile);
    g_LogFile = INVALID_HANDLE_VALUE;
    LeaveCriticalSection(&g_LogLock);
}

void LogLine(const char* format, ...)
{
    char text[1536];
    va_list arguments;
    va_start(arguments, format);
    _vsnprintf_s(text, _TRUNCATE, format, arguments);
    va_end(arguments);
    EnsureLock();
    EnterCriticalSection(&g_LogLock);
    WriteStamped(text);
    LeaveCriticalSection(&g_LogLock);
}

void LogEvent(const char* format, ...)
{
    char text[1536];
    va_list arguments;
    va_start(arguments, format);
    _vsnprintf_s(text, _TRUNCATE, format, arguments);
    va_end(arguments);
    CutText(text, MAX_EVENT_LINE_BYTES);
    EnsureLock();
    EnterCriticalSection(&g_LogLock);
    EndEventSecond(GetTickCount(), false);
    if (g_EventLines < EVENT_LINES_PER_SECOND)
    {
        ++g_EventLines;
        WriteStamped(text);
    }
    else
    {
        ++g_EventsLeftOut;
    }
    LeaveCriticalSection(&g_LogLock);
}

void FlushLog()
{
    EnsureLock();
    EnterCriticalSection(&g_LogLock);
    EndEventSecond(GetTickCount(), false);
    LeaveCriticalSection(&g_LogLock);
}
