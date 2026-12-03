// IImage and Image: a full-screen picture held in an ximage.dll BigImage.
//
// Three users: the startup screen InitializeEngine shows (a stack local), the loading screen,
// and the menu logo of IntroFocus.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp (RTTI .?AUIImage@@).

#pragma once

// The loading screen is DAT_0067c3b8 (+0x04, built by FUN_00579220 through FUN_00565d90); the
// menu logo is IntroFocus +0x210 (destructor FUN_005737c0).

struct IBigImage2;

// RTTI .?AUIImage@@, vftable 0x005e2708: {LAB_00565090 deleting dtor, _purecall, _purecall}.
struct IImage
{
    // FUN_00565080 (body) / LAB_00565090 (deleting): only the vptr store.
    virtual ~IImage();
    // slot 1
    virtual bool Load(char const* path) = 0;
    // slot 2
    virtual void Draw() = 0;
};

// RTTI .?AUImage@@, vftable 0x005e2718: {FUN_005650b0, FUN_00565430, FUN_00565a10}. 0x18 bytes
// (operator new(0x18) in FUN_00565d90).
struct CUIImage : public IImage  // retail: Image
{
    // Inlined at every construction. +0x04..+0x13 are not written.
    CUIImage();
    // FUN_00565010 (FUN_005650b0 deleting).
    ~CUIImage() override;

    // FUN_00565430 (RET 4): by the extension after the last '.', "bmp" (DACOM stricmp) goes to
    // LoadBmp; everything else, including no extension, to LoadTGA.
    bool Load(char const* path) override;
    // FUN_00565a10: nothing without a BigImage; otherwise the 2D ortho set-up, seven saved
    // render states, two texture stages, and the BigImage drawn over the whole surface.
    void Draw() override;

    // FUN_005650d0: release the BigImage and clear +0x14.
    void Release();
    // FUN_005650f0 (RET 4): LoadImageA the DIB <data path>[\]<tgaPath><Path> into a BigImage.
    bool LoadBmp(char const* path);
    // FUN_00565490 (RET 4): map the TGA through a "FileSystem" rooted at tgaPath and build a
    // BigImage from the mapped pixels (32-bit formats only).
    bool LoadTGA(char const* path);

    // +0x04..+0x13 -- nothing in Image's functions or at the three embedding sites reads or
    // writes them (padding of a base or dead fields).
    unsigned char Field_0x04[0x10];
    IBigImage2* m_BigImage; // +0x14

private:
    CUIImage(CUIImage const&) = delete;
    CUIImage& operator=(CUIImage const&) = delete;
};

static_assert(sizeof(void*) != 4 || sizeof(CUIImage) == 0x18, "retail Image is 0x18 bytes");

// FUN_00565d90 (cdecl): operator new(0x18). Caller FUN_00579220.
CUIImage* CreateImage();

// Port-only: where Image::Draw puts its 4:3 picture on a wider surface until told otherwise --
// -1 against the left edge, +1 against the right, 0 centred (the default).
void ImageSetWidescreenAlign(int side);
