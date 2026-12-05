// The MCI "approach 2" player of movie.dll: the MPMCIParent window class and window procedure,
// and the CApproach2Player methods that open, play, stop and close a file through MCIWnd.
//
// Also holds the VC6 basic_string helpers the player's path string needs. Declared in
// Approach2Player.h; only MediaPlayer.cpp uses it, and only when the approach flag is 2.
//
// Retail: movie.dll, class CApproach2Player.

#include "Approach2Player.h"
#include "MediaPlayer.h"
#include "MoviePlayer.h"
#include "Runtime.h"

#include <new>
#include <string.h>
#include <vfw.h>

#pragma comment(lib, "vfw32.lib")

static_assert(sizeof(WNDCLASSEXA) == 0x30, "RegisterClassExA cbSize");
static_assert((WS_CHILD | WS_VISIBLE) == 0x50000000, "CreateWindowEx style");
static_assert(SWP_NOZORDER == 4, "SetWindowPos flags");
static_assert(WM_CREATE == 1 && WM_SIZE == 5 && WM_PAINT == 0x0F && WM_ERASEBKGND == 0x14, "window messages");
static_assert(GWL_USERDATA == -21, "SetWindowLong index");
static_assert((CS_OWNDC | CS_PARENTDC) == 0xA0, "WNDCLASSEXA style at 0x06ac1060");
static_assert((WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | MCIWNDF_NOOPEN | MCIWNDF_NOTIFYMODE | MCIWNDF_NOMENU | MCIWNDF_NOPLAYBAR) == 0x5200810A, "MCIWndCreateA style at 0x06ac1190");
static_assert(MCIWNDM_OPENA == 0x499 && MCI_PLAY == 0x806 && MCI_STOP == 0x808 && MCI_CLOSE == 0x804, "MCI window messages");

uint8_t g_MovieAtexitGuard;

// Helpers local to this file.
namespace
{
    // DAT_06ada238 is four zero bytes. MCIWndCreateA reads it as an empty C string.
    const char g_Approach2EmptyFile[4] = { 0, 0, 0, 0 };

    // PTR_LAB_06ada20c slots after the scalar delete. Retail stores one __amsg_exit address in every slot.
    void Approach2BaseAbort()
    {
        MovieAbortRuntime();
    }
} // namespace

CApproach2Base* CApproach2Base::ScalarDelete(uint8_t flags)
{
    new (this) CApproach2Base;
    if ((flags & 1) != 0)
    {
        MovieOperatorDelete(this);
    }
    return this;
}

void CApproach2Base::DestroyWindows() { Approach2BaseAbort(); }
bool CApproach2Base::OpenFile(const char* /*File*/) { Approach2BaseAbort(); return false; }
void CApproach2Base::Play(int /*Unused*/) { Approach2BaseAbort(); }
LRESULT CApproach2Base::MciStop() { Approach2BaseAbort(); return 0; }
LRESULT CApproach2Base::MciClose() { Approach2BaseAbort(); return 0; }
bool CApproach2Base::IsPlaying() { Approach2BaseAbort(); return false; }
bool CApproach2Base::ReturnFalse() { Approach2BaseAbort(); return false; }
uint8_t CApproach2Base::GetError() { Approach2BaseAbort(); return 0; }
void CApproach2Base::Nop24() { Approach2BaseAbort(); }
void CApproach2Base::Nop28() { Approach2BaseAbort(); }

void CApproach2Player::Nop24() {}
void CApproach2Player::Nop28() {}

// Helpers local to this file.
namespace
{
    // 0x06ac15a9. Catch of the string grow. pType of HandlerType_06adb3a8 is null (catch-all).
    // Replaces the rounded capacity with the requested size and allocates that size plus 2.
    uint8_t* Approach2StringGrowOnAllocFailure(uint32_t size, uint32_t* capacity)
    {
        *capacity = size;
        uint32_t allocBytes = size + 2;
        if ((int32_t)allocBytes < 0)
        {
            allocBytes = 0;
        }
        return (uint8_t*)MovieOperatorNew(allocBytes);
    }
} // namespace

// 0x06ac1000. WNDPROC of MPMCIParent.
LRESULT __stdcall Approach2ParentWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    CApproach2Player* player;
    if (message == WM_CREATE)
    {
        player = static_cast<CApproach2Player*>(reinterpret_cast<CREATESTRUCTA*>(lParam)->lpCreateParams);
        SetWindowLongA(hwnd, GWL_USERDATA, (LONG)(uintptr_t)player);
        player->m_ParentWindow = hwnd;
    }
    else
    {
        player = (CApproach2Player*)(uintptr_t)GetWindowLongA(hwnd, GWL_USERDATA);
    }

    if (player != nullptr)
    {
        return player->HandleParentMessage(message, wParam, lParam);
    }
    return DefWindowProcA(hwnd, message, wParam, lParam);
}

// 0x06ac1060. RegisterClassExA("MPMCIParent").
void __cdecl Approach2RegisterParentClass()
{
    WNDCLASSEXA windowClass;
    memset(&windowClass, 0, sizeof(windowClass));
    windowClass.cbSize = sizeof(WNDCLASSEXA);
    windowClass.style = CS_OWNDC | CS_PARENTDC;
    windowClass.lpfnWndProc = &Approach2ParentWindowProc;
    windowClass.hInstance = GetModuleHandleA(nullptr);
    windowClass.lpszClassName = "MPMCIParent";
    RegisterClassExA(&windowClass);
}

// 0x06ac10b0. UnregisterClassA("MPMCIParent").
void __cdecl Approach2UnregisterParentClass()
{
    HMODULE instance = GetModuleHandleA(nullptr);
    UnregisterClassA("MPMCIParent", instance);
}

// 0x06ac10d0. Constructor of the 0x20-byte approach-2 player.
CApproach2Player::CApproach2Player()
{
    // Retail quirk: the allocator byte is the high byte of this (read off the
    // pushed ECX).
    uint8_t allocator = (uint8_t)((uintptr_t)this >> 24);
    m_Path.m_Allocator = allocator;
    m_Path.m_Ptr = nullptr;
    m_Path.m_Length = 0;
    m_Path.m_Capacity = 0;
    m_MciWindow = nullptr;
    m_Stopped = 1;
    m_Error = 0;
    m_ParentWindow = nullptr;
}

// 0x06ac1100. Scalar deleting destructor.
CApproach2Base* CApproach2Player::ScalarDelete(uint8_t flags)
{
    Destroy();
    if ((flags & 1) != 0)
    {
        MovieOperatorDelete(this);
    }
    return this;
}

// 0x06ac1120. Destroy the MCI child and release the VC6 path.
void CApproach2Player::Destroy()
{
    new (this) CApproach2Player(CApproach2Player::VTABLE_ONLY);
    if (m_ParentWindow != nullptr)
    {
        DestroyWindow(m_MciWindow);
        m_ParentWindow = nullptr;
        m_MciWindow = nullptr;
    }

    char* text = m_Path.m_Ptr;
    if (text != nullptr)
    {
        uint8_t ref = (uint8_t)text[-1];
        if (ref != 0 && ref != 0xFF)
        {
            text[-1] = (char)(ref - 1u);
            m_Path.m_Ptr = nullptr;
            m_Path.m_Length = 0;
            m_Path.m_Capacity = 0;
            new (this) CApproach2Base;
            return;
        }
        MovieOperatorDelete(text - 1);
    }

    m_Path.m_Ptr = nullptr;
    m_Path.m_Length = 0;
    m_Path.m_Capacity = 0;
    new (this) CApproach2Base;
}

// 0x06ac1190. Parent window procedure body. WM_CREATE creates the MCI child.
LRESULT CApproach2Player::HandleParentMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message > WM_PAINT)
    {
        if (message == WM_ERASEBKGND)
        {
            return 1;
        }
        if (message == MCIWNDM_NOTIFYMODE)
        {
            if (lParam == MCI_MODE_STOP)
            {
                m_Stopped = 1;
            }
            return 0;
        }
    }
    else if (message == WM_PAINT)
    {
        if (GetUpdateRect(m_ParentWindow, nullptr, FALSE) != 0)
        {
            PAINTSTRUCT paint;
            BeginPaint(m_ParentWindow, &paint);
            EndPaint(m_ParentWindow, &paint);
        }
        return 0;
    }
    else if (message == WM_CREATE)
    {
        const char* fileName = m_Path.m_Ptr;
        if (fileName == nullptr)
        {
            fileName = g_Approach2EmptyFile;
        }
        HMODULE instance = GetModuleHandleA(nullptr);
        HWND mci = MCIWndCreateA(m_ParentWindow, instance, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | MCIWNDF_NOOPEN | MCIWNDF_NOTIFYMODE | MCIWNDF_NOMENU | MCIWNDF_NOPLAYBAR, fileName);
        m_MciWindow = mci;
        if (mci != nullptr)
        {
            RECT client;
            GetClientRect(m_ParentWindow, &client);
            SetWindowPos(m_MciWindow, nullptr, 0, 0, client.right, client.bottom, SWP_NOZORDER);
            return 0;
        }
        m_Error = 1;
        return 0;
    }
    else if (message == WM_SIZE && m_MciWindow != nullptr)
    {
        RECT client;
        GetClientRect(m_ParentWindow, &client);
        SetWindowPos(m_MciWindow, nullptr, 0, 0, client.right, client.bottom, SWP_NOZORDER);
    }

    return DefWindowProcA(m_MciWindow, message, wParam, lParam);
}

// 0x06ac12f0. Assign the VC6 path and create the MPMCIParent window.
bool CApproach2Player::Open(HWND hwnd, const RECT* clientRect, const char* path)
{
    DestroyWindows();
    m_Stopped = 1;
    m_Error = 0;

    uint32_t length = 0;
    const char* scan = path;
    while (*scan != 0)
    {
        scan += 1;
        length += 1;
    }
    if (length > 0xFFFFFFFD)
    {
        MovieThrowStringTooLong();
    }

    Approach2String* text = &this->m_Path;
    char* existing = text->m_Ptr;
    uint8_t ref = 0;
    bool shared = false;
    if (existing != nullptr)
    {
        ref = (uint8_t)existing[-1];
        if (ref != 0 && ref != 0xFF)
        {
            shared = true;
        }
    }

    if (shared)
    {
        if (length == 0)
        {
            existing[-1] = (char)(ref - 1u);
            text->m_Ptr = nullptr;
            text->m_Length = 0;
            text->m_Capacity = 0;
        }
        else
        {
            text->Grow(length);
            char* dest = text->m_Ptr;
            memcpy(dest, path, length);
            text->m_Length = length;
            dest[length] = 0;
        }
    }
    else if (length == 0)
    {
        text->Release(1);
    }
    else
    {
        if (text->m_Capacity > 0x1F || text->m_Capacity < length)
        {
            text->Release(1);
            text->Grow(length);
        }
        char* dest = text->m_Ptr;
        memcpy(dest, path, length);
        text->m_Length = length;
        dest[length] = 0;
    }

    LONG left = clientRect->left;
    LONG top = clientRect->top;
    LONG width = clientRect->right - left;
    LONG height = clientRect->bottom - top;
    HWND created = CreateWindowExA(
        0,
        "MPMCIParent",
        "TNB",
        WS_CHILD | WS_VISIBLE,
        left,
        top,
        width,
        height,
        hwnd,
        nullptr,
        GetModuleHandleA(nullptr),
        this);
    m_ParentWindow = created;
    if (created == nullptr)
    {
        m_Error = 1;
    }
    return created != nullptr;
}

// 0x06ac1400. Destroy the MCI child if the parent window exists.
void CApproach2Player::DestroyWindows()
{
    if (m_ParentWindow != nullptr)
    {
        DestroyWindow(m_MciWindow);
        m_ParentWindow = nullptr;
        m_MciWindow = nullptr;
    }
}

// 0x06ac1430. MCIWNDM_OPENA (0x499).
bool CApproach2Player::OpenFile(const char* file)
{
    LRESULT result = SendMessageA(m_MciWindow, MCIWNDM_OPENA, 0, (LPARAM)file);
    if (result == 0)
    {
        return true;
    }
    m_Error = 1;
    return false;
}

// 0x06ac1460. MCI_PLAY (0x806). The stack dword is not read.
void CApproach2Player::Play(int /*Unused*/)
{
    LRESULT result = SendMessageA(m_MciWindow, MCI_PLAY, 0, 0);
    if (result == 0)
    {
        m_Stopped = 0;
        return;
    }
    m_Stopped = 1;
}

// 0x06ac1490. MCI_STOP (0x808).
LRESULT CApproach2Player::MciStop()
{
    return SendMessageA(m_MciWindow, MCI_STOP, 0, 0);
}

// 0x06ac14b0. MCI_CLOSE (0x804).
LRESULT CApproach2Player::MciClose()
{
    return SendMessageA(m_MciWindow, MCI_CLOSE, 0, 0);
}

// 0x06ac14d0. True when m_Stopped is 0.
bool CApproach2Player::IsPlaying()
{
    uint8_t flag = m_Stopped;
    return flag == 0;
}

// 0x06ac14e0. Returns false. Slot +0x1c of PTR_FUN_06ada1e0 has no call site in
// movie.dll.
bool CApproach2Player::ReturnFalse()
{
    return false;
}

// 0x06ac14f0. Returns m_Error (+0x0d). UpdateMovie is the only caller.
uint8_t CApproach2Player::GetError()
{
    return m_Error;
}

// 0x06ac1500. VC6 string tidy. FreeBuffers == 0 only zeros ptr/len/cap.
void  Approach2String::Release(char freeBuffers)
{
    if (freeBuffers != 0 && m_Ptr != nullptr)
    {
        uint8_t ref = (uint8_t)m_Ptr[-1];
        if (ref == 0 || ref == 0xFF)
        {
            MovieOperatorDelete(m_Ptr - 1);
        }
        else
        {
            m_Ptr[-1] = (char)(ref - 1u);
        }
    }
    m_Ptr = nullptr;
    m_Length = 0;
    m_Capacity = 0;
}

// 0x06ac1550. VC6 basic_string grow.
void Approach2String::Grow(uint32_t size)
{
    uint32_t capacity = size | 0x1F;
    if (capacity > 0xFFFFFFFD)
    {
        capacity = size;
    }
    uint32_t allocBytes = capacity + 2;
    if ((int32_t)allocBytes < 0)
    {
        allocBytes = 0;
    }

    uint8_t* block;
    try
    {
        block = (uint8_t*)MovieOperatorNew(allocBytes);
    }
    catch (...)
    {
        block = Approach2StringGrowOnAllocFailure(size, &capacity);
    }
    GrowInstall(block, capacity);
}

// 0x06ac15d0. Continuation after the allocation, a block of Grow: EBX = this, ESI = capacity,
// [EBP+8] = block.
void Approach2String::GrowInstall(uint8_t* block, uint32_t capacity)
{
    uint32_t oldLength = m_Length;
    if (oldLength != 0)
    {
        uint32_t copyLength = oldLength;
        if (oldLength > capacity)
        {
            copyLength = capacity;
        }
        memcpy(block + 1, m_Ptr, copyLength);
    }

    char* oldPtr = m_Ptr;
    if (oldPtr != nullptr)
    {
        uint8_t ref = (uint8_t)oldPtr[-1];
        if (ref == 0 || ref == 0xFF)
        {
            MovieOperatorDelete(oldPtr - 1);
        }
        else
        {
            oldPtr[-1] = (char)(ref - 1u);
        }
    }

    m_Length = 0;
    char* newPtr = (char*)(block + 1);
    m_Ptr = newPtr;
    newPtr[-1] = 0;
    this->m_Capacity = capacity;
    uint32_t newLength = capacity;
    if (oldLength <= capacity)
    {
        newLength = oldLength;
    }
    m_Length = newLength;
    newPtr[newLength] = 0;
}

// 0x06ac1660. Set the atexit guard bit, then register the empty terminator.
void __cdecl Approach2RegisterEmptyAtexit()
{
    uint8_t guard = g_MovieAtexitGuard;
    if ((guard & 1) == 0)
    {
        g_MovieAtexitGuard = (uint8_t)(guard | 1u);
    }
    MovieRegisterAtexit(&Movie_Nop);
}

// 0x06ac1a80. Identical to 0x06ac1660: a set guard bit skips only the store;
// both always register FUN_06ac1ce0 (Movie_Nop).
void __cdecl Approach2RepeatEmptyAtexit()
{
    uint8_t guard = g_MovieAtexitGuard;
    if ((guard & 1) == 0)
    {
        g_MovieAtexitGuard = (uint8_t)(guard | 1u);
    }
    MovieRegisterAtexit(&Movie_Nop);
}

