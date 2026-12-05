// The seven exported MediaPlayer functions of movie.dll and the module state they share.
//
// PlayMovie hands off to BuildAndRunWmAsfGraph (MoviePlayer.cpp) for the DirectShow path, or to the
// MCI player of Approach2Player.cpp when the approach flag is 2. UpdateMovie reports whether the
// movie is over, and Movie_ReleaseComAndRestoreWndProc tears the graph down and restores the
// window procedure. Declared in MediaPlayer.h.
//
// Retail: movie.dll, namespace MediaPlayer.

#include "MediaPlayer.h"
#include "MoviePlayer.h"
#include "Approach2Player.h"
#include "Runtime.h"
#include <dshow.h>
#include <stdio.h>
#include <cstring>
#include <new>

// Global state variables initialization
MediaPlayer::Approach g_StateFlag = MediaPlayer::APPROACH_STANDARD;
CApproach2Player* g_PlayerObject = nullptr; // DAT_06ae092c
IGraphBuilder* g_GraphBuilder = nullptr; // DAT_06ae0940
IMediaEventEx* g_MediaEventEx = nullptr; // DAT_06ae0934
IMediaControl* g_MediaControl = nullptr; // DAT_06ae0938
IBasicVideo* g_BasicVideo = nullptr; // DAT_06ae0944
IVideoWindow* g_VideoWindow = nullptr; // DAT_06ae093c
int g_InitSuccess = 0;
unsigned char g_Playing = 0;
HWND g_HwndParent = nullptr;
WNDPROC g_OriginalWndProc = nullptr;
IUnknown* g_ServiceProvider = nullptr; // DAT_06ae0948
HMODULE g_MovieModule = nullptr; // DAT_06ae0904

// 0x06ac16a0
bool __cdecl Movie_LogNegativeCode(long code, const char* file, int line)
{
    char buffer[0x400];
    if (code >= 0)
        return code < 0;

    wsprintfA(buffer, "Error code = %08X, file=%s, line=%d", code, file, line);
    char* end = buffer;
    while (*end != 0)
    {
        end++;
    }
    *reinterpret_cast<unsigned short*>(end) = 0x000A;
    OutputDebugStringA(buffer);
    return code < 0;
}

// 0x06ac1bd0
bool __cdecl Movie_IsPlaying()
{
    return g_Playing != 0;
}

// 0x06ac1ce0
void __cdecl Movie_Nop()
{
}

// Helpers local to this file.
namespace
{
    void ReleaseApproach2Object()
    {
        CApproach2Player* object = g_PlayerObject;
        if (object == nullptr)
        {
            return;
        }

        object->MciClose();

        object = g_PlayerObject;
        if (object == nullptr)
        {
            return;
        }

        object->DestroyWindows();

        object = g_PlayerObject;
        if (object != nullptr)
        {
            object->ScalarDelete(1);
        }
        g_PlayerObject = nullptr;
    }
} // namespace

// 0x06ac1be0
void __cdecl Movie_ReleaseComAndRestoreWndProc()
{
    IMediaEventEx* video = g_MediaEventEx;
    if (video != nullptr)
    {
        video->SetNotifyWindow(0, 0, 0);
        video = g_MediaEventEx;
        video->Release();
        g_MediaEventEx = nullptr;
    }

    IMediaControl* media = g_MediaControl;
    if (media != nullptr)
    {
        media->Stop();
        media = g_MediaControl;
    }

    IVideoWindow* window = g_VideoWindow;
    if (window != nullptr)
    {
        window->put_Visible(OAFALSE);
        window = g_VideoWindow;
        window->put_Owner(0);
        media = g_MediaControl;
        window = g_VideoWindow;
    }

    if (media != nullptr)
    {
        media->Release();
        window = g_VideoWindow;
        g_MediaControl = nullptr;
    }

    IBasicVideo* basic = g_BasicVideo;
    if (basic != nullptr)
    {
        basic->Release();
        window = g_VideoWindow;
        g_BasicVideo = nullptr;
    }

    if (window != nullptr)
    {
        window->Release();
        g_VideoWindow = nullptr;
    }

    IGraphBuilder* graph = g_GraphBuilder;
    if (graph != nullptr)
    {
        graph->Release();
        g_GraphBuilder = nullptr;
    }

    IUnknown* callback = g_ServiceProvider;
    if (callback != nullptr)
    {
        callback->Release();
        g_ServiceProvider = nullptr;
    }

    if (g_OriginalWndProc != nullptr)
    {
        SetWindowLongA(g_HwndParent, GWL_WNDPROC, (LONG)reinterpret_cast<LONG_PTR>(g_OriginalWndProc));
        g_OriginalWndProc = nullptr;
    }

    g_Playing = 0;
}

// Exported function implementations

namespace MediaPlayer
{

void __cdecl Startup()
{
    g_MovieModule = GetModuleHandleA(nullptr);
    if (g_StateFlag == APPROACH_MCI)
    {
        Approach2RegisterParentClass();
    }
}

bool __cdecl UpdateMovie()
{
    Sleep(0x12c);
    if (g_StateFlag == APPROACH_STANDARD)
    {
        return Movie_IsPlaying();
    }

    CApproach2Player* object = g_PlayerObject;
    if (object == nullptr)
        return false;

    unsigned char status = object->GetError();
    if (status == 0)
    {
        object = g_PlayerObject;
        return object->IsPlaying();
    }
    return false;
}

void __cdecl StopMovie()
{
    if (g_StateFlag == APPROACH_STANDARD)
    {
        Movie_ReleaseComAndRestoreWndProc();
        return;
    }

    CApproach2Player* object = g_PlayerObject;
    if (object != nullptr)
    {
        object->MciClose();
    }
}

long __cdecl PlayMovie(HWND hwnd, bool fullscreen, const char* path)
{
    if (g_StateFlag == APPROACH_STANDARD)
    {
        return BuildAndRunWmAsfGraph(hwnd, (int)fullscreen, path);
    }

    const char* pathForPlay = path;
    char pathBuf[0x208];
    if (path[1] != ':')
    {
        GetCurrentDirectoryA(MAX_PATH, pathBuf);
        char* term = pathBuf;
        while (*term != 0)
        {
            term++;
        }
        *reinterpret_cast<unsigned short*>(term) = 0x005C;

        char* dest = pathBuf;
        const char* src = path;
        while (*dest != 0)
        {
            dest++;
        }
        while (*src != 0)
        {
            *dest = *src;
            dest++;
            src++;
        }
        *dest = 0;

        pathForPlay = pathBuf;
        if (pathBuf[0] != 0)
        {
            char* cursor = pathBuf;
            for (;;)
            {
                bool advance = true;
                if (cursor[0] == '\\' && cursor[1] == '.' && cursor[2] == '.')
                {
                    char* previous = cursor - 1;
                    if (previous != pathBuf)
                    {
                        bool collapsed = false;
                        for (;;)
                        {
                            if (*previous == '\\')
                            {
                                const char* tail = cursor + 3;
                                size_t count = 0;
                                const char* scan = tail;
                                while (*scan != 0)
                                {
                                    scan++;
                                    count++;
                                }
                                count = count + 1;
                                memmove(previous, tail, count);
                                cursor = previous;
                                collapsed = true;
                                break;
                            }
                            previous--;
                            if (previous == pathBuf)
                            {
                                break;
                            }
                        }
                        if (collapsed)
                        {
                            if (cursor == pathBuf)
                            {
                                cursor++;
                            }
                            advance = false;
                        }
                    }
                }
                if (advance)
                {
                    cursor++;
                }
                if (*cursor == 0)
                {
                    break;
                }
            }
        }
    }

    if (g_StateFlag == APPROACH_STANDARD)
    {
        Movie_Nop();
    }
    else
    {
        ReleaseApproach2Object();
    }

    RECT clientRect;
    GetClientRect(hwnd, &clientRect);
    char debugBuf[0x400];
    sprintf(debugBuf, "Client rect: %d, %d, %d, %d\n",
            clientRect.left, clientRect.top, clientRect.right, clientRect.bottom);
    OutputDebugStringA(debugBuf);

    int flag = g_StateFlag;
    flag = flag - 1;
    if (flag == 0)
    {
        return 1;
    }
    flag = flag - 1;
    if (flag != 0)
    {
        return 1;
    }

    CApproach2Player* object = nullptr;
    void* allocated = MovieOperatorNew(sizeof(CApproach2Player));
    if (allocated != nullptr)
    {
        try
        {
            object = new (allocated) CApproach2Player();
        }
        catch (...)
        {
            MovieOperatorDelete(allocated);
            throw;
        }
    }

    object->Open(hwnd, &clientRect, pathForPlay);
    g_PlayerObject = object;
    object->Play((int)fullscreen);
    return 0;
}

void __cdecl FreeMovie()
{
    if (g_StateFlag == APPROACH_STANDARD)
    {
        Movie_Nop();
        return;
    }
    ReleaseApproach2Object();
}

void __cdecl Shutdown()
{
    if (g_StateFlag == APPROACH_STANDARD)
    {
        Movie_Nop();
    }
    else
    {
        ReleaseApproach2Object();
    }

    if (g_StateFlag == APPROACH_STANDARD)
    {
        Movie_Nop();
        return;
    }
    if (g_StateFlag == APPROACH_MCI)
    {
        Approach2UnregisterParentClass();
    }
}

void __cdecl SetApproach(Approach)
{
    g_StateFlag = APPROACH_STANDARD;
}

} // namespace MediaPlayer
