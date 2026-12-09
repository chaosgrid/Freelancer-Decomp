// Declarations of the MCI "approach 2" player of movie.dll: CApproach2Player, its base class
// whose methods abort, the VC6 string it embeds, and the MPMCIParent window class helpers.
//
// The player only runs when the approach flag is already 2; the shipped game uses the
// DirectShow path. docs/re/movie.md describes both.
//
// Retail: movie.dll, class CApproach2Player.

#pragma once

#include <windows.h>
#include <stddef.h>
#include <stdint.h>

// The VC6 basic_string<char> that holds the path of CApproach2Player.
// Ptr addresses the characters; the allocation byte immediately before Ptr is the refcount
// (0 or 0xFF: unique/frozen, operator delete the block; otherwise decrement and detach).
struct Approach2String
{
    uint8_t Allocator;
    char* Ptr;
    uint32_t Length;
    uint32_t Capacity;

    // VC6 string tidy. freeBuffers == 0 only zeros the fields.
    void  Release(char freeBuffers);
    // VC6 basic_string grow.
    void  Grow(uint32_t size);

private:
    // The rest of Grow: copies the old text into block, frees or detaches the old allocation
    // and installs block with capacity.
    void  GrowInstall(uint8_t* block, uint32_t capacity);
};

// The base of the approach-2 player; every method after the destructor aborts the runtime.
struct CApproach2Base
{
    virtual ~CApproach2Base() {}
    virtual void DestroyWindows();
    virtual bool OpenFile(const char* file);
    virtual void Play(int unused);
    virtual LRESULT MciStop();
    virtual LRESULT MciClose();
    virtual bool IsPlaying();
    virtual bool ReturnFalse();
    virtual uint8_t GetError();
    virtual void Nop24();
    virtual void Nop28();

    CApproach2Base() {}

    // Players live on movie.dll's own heap (MovieOperatorNew) and go back to it.
    static void operator delete(void* block);
};

// The MCI player of approach 2: an MPMCIParent window with an MCIWnd child.
struct CApproach2Player : CApproach2Base
{
    CApproach2Player();
    // Destroys the MCI child window and releases the path.
    ~CApproach2Player() override;

    void DestroyWindows() override;
    bool OpenFile(const char* file) override;
    void Play(int unused) override;
    LRESULT MciStop() override;
    LRESULT MciClose() override;
    bool IsPlaying() override;
    bool ReturnFalse() override;
    uint8_t GetError() override;
    void Nop24() override;
    void Nop28() override;

    bool Open(HWND hwnd, const RECT* clientRect, const char* path);
    LRESULT HandleParentMessage(UINT message, WPARAM wParam, LPARAM lParam);

    void SetParentWindow(HWND value) { m_ParentWindow = value; }

private:
    HWND m_ParentWindow; // MPMCIParent
    HWND m_MciWindow;    // MCIWndCreateA child
    uint8_t m_Stopped;  // 1 until MCI_PLAY returns 0; MCI_MODE_STOP sets it back to 1
    uint8_t m_Error;
    Approach2String m_Path;
};

// The window procedure of class MPMCIParent.
LRESULT __stdcall Approach2ParentWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

// Called from MediaPlayer::Startup only when g_StateFlag is APPROACH_MCI. Registers MPMCIParent.
void __cdecl Approach2RegisterParentClass();

// Called from MediaPlayer::Shutdown when g_StateFlag is APPROACH_MCI. Unregisters MPMCIParent.
void __cdecl Approach2UnregisterParentClass();
