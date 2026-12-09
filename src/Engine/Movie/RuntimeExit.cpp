// Runtime errors and exit: the R60xx messages, exit and _amsg_exit, the onexit table and its
// .CRT$XIC initialiser.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

#include <string.h>

// Variables local to this file.
namespace
{
    int g_MovieStreamCount = 0;

    int g_MovieErrorMode = 0;
    int g_MovieAppType = 0;

    void (__cdecl* g_MovieRuntimeHook)() = nullptr;
    int g_MovieExitInProgress = 0;
    int g_MovieExitMarked = 0;
    uint8_t g_MovieExitQuick = 0;

    void (__cdecl** g_MovieOnexitBegin)() = nullptr;
    void (__cdecl** g_MovieOnexitEnd)() = nullptr;
} // namespace

struct MovieRuntimeErrorEntry
{
    uint32_t Code;
    const char* Text;
};

// Helpers local to this file.
namespace
{
    const MovieRuntimeErrorEntry g_MovieRuntimeErrors[] = {
        { 0x02, "R6002\r\n- floating point not loaded\r\n" },
        { 0x08, "R6008\r\n- not enough space for arguments\r\n" },
        { 0x09, "R6009\r\n- not enough space for environment\r\n" },
        { 0x0A, "\r\nabnormal program termination\r\n" },
        { 0x10, "R6016\r\n- not enough space for thread data\r\n" },
        { 0x11, "R6017\r\n- unexpected multithread lock error\r\n" },
        { 0x12, "R6018\r\n- unexpected heap error\r\n" },
        { 0x13, "R6019\r\n- unable to open console device\r\n" },
        { 0x18, "R6024\r\n- not enough space for _onexit/atexit table\r\n" },
        { 0x19, "R6025\r\n- pure virtual function call\r\n" },
        { 0x1A, "R6026\r\n- not enough space for stdio initialization\r\n" },
        { 0x1B, "R6027\r\n- not enough space for lowio initialization\r\n" },
        { 0x1C, "R6028\r\n- unable to initialize heap\r\n" },
        { 0x78, "DOMAIN error\r\n" },
        { 0x79, "SING error\r\n" },
        { 0x7A, "TLOSS error\r\n" },
        { 0xFC, "\r\n" },
        { 0xFF, "runtime error " }
    };

    // Load user32 MessageBoxA / GetActiveWindow / GetLastActivePopup.
    // Retail: 0x06ad6790
    int MovieRuntimeMessageBox(const char* text, const char* caption, unsigned int flags)
    {
        static int (WINAPI* gMessageBoxA)(HWND, LPCSTR, LPCSTR, UINT) = nullptr;
        static HWND (WINAPI* gGetActiveWindow)() = nullptr;
        static HWND (WINAPI* gGetLastActivePopup)(HWND) = nullptr;
        if (gMessageBoxA == nullptr)
        {
            HMODULE user = LoadLibraryA("user32.dll");
            if (user == nullptr)
            {
                return 0;
            }
            gMessageBoxA = (int (WINAPI*)(HWND, LPCSTR, LPCSTR, UINT))GetProcAddress(user, "MessageBoxA");
            if (gMessageBoxA == nullptr)
            {
                return 0;
            }
            gGetActiveWindow = (HWND (WINAPI*)())GetProcAddress(user, "GetActiveWindow");
            gGetLastActivePopup = (HWND (WINAPI*)(HWND))GetProcAddress(user, "GetLastActivePopup");
        }
        HWND owner = nullptr;
        if (gGetActiveWindow != nullptr)
        {
            owner = gGetActiveWindow();
            if (owner != nullptr && gGetLastActivePopup != nullptr)
            {
                owner = gGetLastActivePopup(owner);
            }
        }
        return gMessageBoxA(owner, text, caption, flags);
    }
} // namespace

// MessageBox, or WriteFile when the error mode asks for the console.
// Retail: 0x06ad2df1
void MovieRuntimeError(unsigned int code)
{
    int count = (int)(sizeof(g_MovieRuntimeErrors) / sizeof(g_MovieRuntimeErrors[0]));
    int index = 0;
    while (index < count && g_MovieRuntimeErrors[index].Code != code)
    {
        index = index + 1;
    }
    if (index >= count)
    {
        return;
    }
    const char* text = g_MovieRuntimeErrors[index].Text;
    if (g_MovieErrorMode == 1 || (g_MovieErrorMode == 0 && g_MovieAppType == 1))
    {
        DWORD written = 0;
        HANDLE err = GetStdHandle((DWORD)-12);
        WriteFile(err, text, (DWORD)strlen(text), &written, nullptr);
        return;
    }
    if (code == 0xFC)
    {
        return;
    }
    char name[MAX_PATH];
    if (GetModuleFileNameA(nullptr, name, MAX_PATH) == 0)
    {
        strcpy(name, "<program name unknown>");
    }
    if (strlen(name) + 1 > 0x3Cu)
    {
        char* tail = name + strlen(name) - 0x3B;
        strncpy(tail, "...", 3);
    }
    char message[0xA4];
    strcpy(message, "Runtime Error!\n\nProgram: ");
    strcat(message, name);
    strcat(message, "\n\n");
    strcat(message, text);
    MovieRuntimeMessageBox(message, "Microsoft Visual C++ Runtime Library", 0x12010);
}

// Helpers local to this file.
namespace
{
    // Extra report before the numbered message. Not taken while both
    // mode globals stay 0.
    // Retail: 0x06ad2db8
    void MovieRuntimeErrorBanner()
    {
        if (!(g_MovieErrorMode == 1 || (g_MovieErrorMode == 0 && g_MovieAppType == 1)))
            return;

        MovieRuntimeError(0xFC);
        if (g_MovieRuntimeHook != nullptr)
        {
            g_MovieRuntimeHook();
        }
        MovieRuntimeError(0xFF);
    }

    // SetUnhandledExceptionFilter(saved).
    // Retail: 0x06ad532e
    void MovieRestoreUnhandledFilter()
    {
        SetUnhandledExceptionFilter(g_MovieSavedFilter);
    }

    // Takes and drops lock 2; g_MovieStreamCount stays 0, so the FILE walk is never taken.
    // Retail: 0x06ad890c
    void MovieFlushStreams()
    {
        MovieLock(2);
        if (g_MovieStreamCount > 0)
        {
            MovieUnlock(2);
            return;
        }
        MovieUnlock(2);
    }

    // Runs only when MovieDoExit walks the onexit table, so never from MovieExit.
    // Retail: 0x06ad5c72
    void MovieCrtTermIo()
    {
        MovieFlushStreams();
        if (g_MovieExitQuick == 0)
        {
            return;
        }
    }

    void MovieCallInitterm(void (__cdecl** begin)(), void (__cdecl** end)())
    {
        void (__cdecl** cursor)() = begin;
        while (cursor < end)
        {
            if (*cursor != nullptr)
            {
                (*cursor)();
            }
            cursor = cursor + 1;
        }
    }

    void (__cdecl* g_MoviePreTerms[2])() = { nullptr, MovieCrtTermIo };
    void (__cdecl* g_MovieTerms[2])() = { nullptr, MovieRestoreUnhandledFilter };

    // __exit passes (code, 1, 0): skip the onexit walk, run the
    // second terminator, ExitProcess.
    // Retail: 0x06ad14d5
    void MovieDoExit(unsigned int code, int skipOnexit, int quickFlag)
    {
        MovieLockOnexit();
        if (g_MovieExitInProgress == 1)
        {
            TerminateProcess(GetCurrentProcess(), code);
        }
        g_MovieExitMarked = 1;
        g_MovieExitQuick = (uint8_t)quickFlag;
        if (skipOnexit == 0)
        {
            if (g_MovieOnexitBegin != nullptr)
            {
                void (__cdecl** cursor)() = g_MovieOnexitEnd - 1;
                if (cursor >= g_MovieOnexitBegin)
                {
                    for (;;)
                    {
                        if (*cursor != nullptr)
                        {
                            (*cursor)();
                        }
                        if (cursor <= g_MovieOnexitBegin)
                        {
                            break;
                        }
                        cursor = cursor - 1;
                    }
                }
            }
            MovieCallInitterm(&g_MoviePreTerms[0], &g_MoviePreTerms[2]);
        }
        MovieCallInitterm(&g_MovieTerms[0], &g_MovieTerms[2]);
        if (quickFlag != 0)
        {
            MovieUnlockOnexit();
            return;
        }
        g_MovieExitInProgress = 1;
        ExitProcess(code);
    }
} // namespace

// __exit.
// Retail: 0x06ad14b5
void MovieExit(int code)
{
    MovieDoExit((unsigned int)code, 1, 0);
}

// __amsg_exit.
// Retail: 0x06acff18
void MovieAmsgExit(int runtimeError)
{
    if (g_MovieErrorMode == 1 || (g_MovieErrorMode == 0 && g_MovieAppType == 1))
    {
        MovieRuntimeErrorBanner();
    }
    MovieRuntimeError((unsigned int)runtimeError);
    MovieExit(0xFF);
}

// Helpers local to this file.
namespace
{
    // malloc(0x80). Failure is __amsg_exit(0x18).
    // Returns 0. The original returns the nonzero g_MovieOnexitEnd, which the UCRT would
    // treat as a failed .CRT$XI initializer.
    // Retail: 0x06acf888
    int __cdecl MovieInitOnexitTable()
    {
        MovieInitStaticLocks();
        if (g_MovieCrtHeap == nullptr)
        {
            MovieHeapInit(1);
        }
        void* block = MovieNhMalloc(0x80, 0);
        g_MovieOnexitBegin = (void (__cdecl**)())block;
        if (block == nullptr)
        {
            MovieAmsgExit(0x18);
        }
        g_MovieOnexitBegin[0] = nullptr;
        g_MovieOnexitEnd = g_MovieOnexitBegin;
        return 0;
    }
} // namespace

#pragma section(".CRT$XIC", long, read)
extern "C" __declspec(allocate(".CRT$XIC")) int (__cdecl* g_MovieOnexitCrtInit)() = MovieInitOnexitTable;
#pragma comment(linker, "/include:_g_MovieOnexitCrtInit")
