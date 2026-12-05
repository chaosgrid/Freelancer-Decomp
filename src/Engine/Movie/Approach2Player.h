// Declarations of the MCI "approach 2" player of movie.dll: CApproach2Player, its base class
// with the retail vtable, the VC6 string it embeds, and the MPMCIParent window class helpers.
//
// The player only runs when the approach flag is already 2; the shipped game uses the
// DirectShow path. docs/re/movie.md describes both.
//
// Retail: movie.dll, class CApproach2Player.

#pragma once

#include <windows.h>
#include <stddef.h>
#include <stdint.h>

// VC6 basic_string<char> embedded at CApproach2Player+0x10. 0x10 bytes.
// Ptr addresses the characters; the allocation byte immediately before Ptr is the refcount
// (0 or 0xFF: unique/frozen, operator delete the block; otherwise decrement and detach).
struct Approach2String
{
    uint8_t m_Allocator; // +0x00
    char* m_Ptr;         // +0x04
    uint32_t m_Length;   // +0x08
    uint32_t m_Capacity; // +0x0C

    // RET 4. VC6 string tidy. FreeBuffers == 0 only zeros the fields.
    void  Release(char freeBuffers);
    // RET 4. VC6 basic_string grow.
    void  Grow(uint32_t size);

private:
    // 0x06ac15d0, a block inside Grow: copies the old text into Block, frees or detaches the
    // old allocation and installs Block with Capacity.
    void  GrowInstall(uint8_t* block, uint32_t capacity);
};

// PTR_LAB_06ada20c. Eleven thiscall slots. Slots after the scalar delete call __amsg_exit.
// Destroy writes this vtable over the derived one; the compiler emits it for this base.
struct CApproach2Base
{
    virtual CApproach2Base* ScalarDelete(uint8_t flags);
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
};

// PTR_FUN_06ada1e0. Same eleven slots. Retail operator new(0x20), then this constructor.
// Padding at +0x0E and string +0x01..+0x03 is not written.
struct CApproach2Player : CApproach2Base
{
    enum VtableOnly { VTABLE_ONLY };

    CApproach2Player();
    // Body is empty. The prologue only stores this class's vtable, which is what
    // 0x06ac1120 does with `mov [this], PTR_FUN_06ada1e0` before it touches the fields.
    CApproach2Player(VtableOnly) {}

    CApproach2Base* ScalarDelete(uint8_t flags) override;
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

    void Destroy();
    bool Open(HWND hwnd, LONG* clientRect, const char* path);
    LRESULT HandleParentMessage(UINT message, WPARAM wParam, LPARAM lParam);

    HWND m_ParentWindow; // +0x04 MPMCIParent
    HWND m_MciWindow;    // +0x08 MCIWndCreateA child
    uint8_t m_Stopped;  // +0x0C 1 until MCI_PLAY returns 0; MCI_MODE_STOP sets it back to 1
    uint8_t m_Error;    // +0x0D
    Approach2String m_Path; // +0x10
};

static_assert(sizeof(Approach2String) == 0x10, "VC6 string");
static_assert(offsetof(Approach2String, m_Ptr) == 0x4, "string ptr");
static_assert(offsetof(Approach2String, m_Length) == 0x8, "string length");
static_assert(offsetof(Approach2String, m_Capacity) == 0xC, "string capacity");
static_assert(sizeof(CApproach2Base) == 4, "vfptr only");
static_assert(sizeof(CApproach2Player) == 0x20, "operator new(0x20)");
static_assert(offsetof(CApproach2Player, m_ParentWindow) == 0x4, "hwnd");
static_assert(offsetof(CApproach2Player, m_MciWindow) == 0x8, "mci wnd");
static_assert(offsetof(CApproach2Player, m_Stopped) == 0xC, "stopped");
static_assert(offsetof(CApproach2Player, m_Error) == 0xD, "error");
static_assert(offsetof(CApproach2Player, m_Path) == 0x10, "string");

// DAT_06ae1208. Bit 0 is set by Approach2RegisterEmptyAtexit and Approach2RepeatEmptyAtexit.
extern uint8_t g_MovieAtexitGuard;

// stdcall WNDPROC of class MPMCIParent, RET 0x10.
LRESULT __stdcall Approach2ParentWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

// Called from MediaPlayer::Startup only when DAT_06ae0930 == 2. Registers MPMCIParent.
void __cdecl Approach2RegisterParentClass();

// Called from MediaPlayer::Shutdown when DAT_06ae0930 == 2. UnregisterClass MPMCIParent.
void __cdecl Approach2UnregisterParentClass();

// CRT initializer: guard bit 0, then atexit of the empty Movie_Nop.
void __cdecl Approach2RegisterEmptyAtexit();

// 0x06ac1a80. Second _initterm slot (06add008). Same body as Approach2RegisterEmptyAtexit.
void __cdecl Approach2RepeatEmptyAtexit();
